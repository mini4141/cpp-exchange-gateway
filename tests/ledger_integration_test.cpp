// Runs against a real PostgreSQL 16 with the migrations and the seed applied.
#include <gtest/gtest.h>

#include <cstdlib>
#include <string>
#include <thread>

#include "gateway/ledger/ledger.hpp"

namespace ceg {
namespace {

class LedgerIntegrationTest : public testing::Test {
 protected:
  LedgerIntegrationTest() : db_(url()) {
    session_ = "t" + std::to_string(now_ns() % 100'000'000);
    prepare(ctx_);
  }
  static std::string url() {
    const char* value = std::getenv("DATABASE_URL");
    if (value == nullptr) throw std::runtime_error("DATABASE_URL is required");
    return value;
  }
  void prepare(Context& ctx) const {
    ctx.venue_session = session_;
    ctx.instruments.push_back({0, FixedString<16>("ALFA"), 100});
  }
  [[nodiscard]] LedgerItem fill(std::uint32_t seq, const std::string& exec) const {
    LedgerItem item;
    item.kind = LedgerItem::Kind::Execution;
    item.seq = seq;
    auto& e = item.execution;
    e.cl_ord_id.assign(session_ + "-1");
    e.exec_id.assign(session_ + "-" + exec);
    e.exec_type = 'F';
    e.ord_status = '1';
    e.order_qty = 1'000;
    e.price = 1'012'500;
    e.last_qty = 4;
    e.last_price = 1'012'500;
    return item;
  }
  std::int64_t count(const std::string& what) {
    return db_.query(("SELECT " + what + " FROM fills WHERE exec_id LIKE $1 || '-%'").c_str(), {session_})
        .number(0, 0);
  }

  Context ctx_;
  Database db_;
  std::string session_;
};

TEST_F(LedgerIntegrationTest, BooksAFillOnceWithBalancedEntriesAndItsSequenceNumber) {
  Ledger ledger(ctx_, url(), "CEG", "SIMEX");
  (void)ledger.restore();
  ledger.apply(fill(7, "e1"));
  ledger.apply(fill(7, "e1"));  // the same execution again, as after a resend

  EXPECT_EQ(count("count(*)"), 1);
  EXPECT_EQ(ctx_.counters.fills_booked, 1U);
  EXPECT_EQ(ctx_.counters.fills_duplicate, 1U);
  const auto entries = db_.query(
      "SELECT string_agg(account || '=' || amount, ' ' ORDER BY account), sum(amount) FROM ledger_entries "
      "JOIN fills f ON f.id = fill_id WHERE f.exec_id = $1", {session_ + "-e1"});
  EXPECT_EQ(entries.get(0, 0), "cash=-405.0040 fees=0.0040 position:ALFA=405.0000");
  EXPECT_EQ(entries.get(0, 1), "0.0000");

  Context restarted;
  prepare(restarted);
  Ledger after_restart(restarted, url(), "CEG", "SIMEX");
  const auto state = after_restart.restore();
  EXPECT_EQ(state.last_in_seq, 7U);
  EXPECT_EQ(state.next_out_seq, 501U);
}

TEST_F(LedgerIntegrationTest, RetriesSerializationFailuresWithoutLosingAFill) {
  constexpr int kPerWriter = 100;
  Context other;
  prepare(other);
  Ledger first(ctx_, url(), "CEG", "SIMEX");
  Ledger second(other, url(), "CEG", "SIMEX");
  (void)first.restore();
  {
    // Two writers on the same session row force real 40001 errors.
    std::jthread a([&] { for (int i = 0; i < kPerWriter; ++i) first.apply(fill(1, "a" + std::to_string(i))); });
    std::jthread b([&] { for (int i = 0; i < kPerWriter; ++i) second.apply(fill(1, "b" + std::to_string(i))); });
  }
  EXPECT_EQ(count("count(*)"), 2 * kPerWriter);
  EXPECT_GT(ctx_.counters.serialization_retries + other.counters.serialization_retries, 0U);
}

TEST_F(LedgerIntegrationTest, DatabaseRefusesAnUnbalancedFill) {
  Ledger ledger(ctx_, url(), "CEG", "SIMEX");
  (void)ledger.restore();
  ledger.apply(fill(1, "e1"));
  db_.query("BEGIN");
  db_.query("UPDATE ledger_entries SET amount = amount + 1 WHERE account = 'cash' AND fill_id = "
            "(SELECT id FROM fills WHERE exec_id = $1)", {session_ + "-e1"});
  EXPECT_THROW(db_.query("COMMIT"), DatabaseError);
}

}  // namespace
}  // namespace ceg
