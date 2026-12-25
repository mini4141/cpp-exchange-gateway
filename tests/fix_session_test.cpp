#include "gateway/fix/session.hpp"

#include <gtest/gtest.h>

#include <string>
#include <vector>

namespace ceg::fix {
namespace {

struct RecordingIo final : SessionIo {
  std::vector<std::string> sent;
  std::string closed;
  void send(std::string_view bytes) override { sent.emplace_back(bytes); }
  void disconnect(std::string_view reason) override { closed = reason; }
  void fatal(std::string_view reason) override { closed = reason; }
  [[nodiscard]] Message last() const { return Message(sent.back()); }
};

class FixSessionTest : public testing::Test {
 protected:
  FixSessionTest() {
    ctx_.venue_session = "abc123";
    ctx_.instruments.push_back({0, FixedString<16>("ALFA"), 100});
    ctx_.out_reserved = 10'000;
  }

  static std::string venue(char type, std::uint32_t seq, bool dup = false,
                           const std::vector<std::pair<int, std::string>>& fields = {}) {
    Encoder m(type, "SIMEX", "CEG", seq, 0, dup);
    for (const auto& [number, value] : fields) m.field(number, value);
    return std::string(m.finish());
  }
  static std::string fill(std::uint32_t seq, bool dup) {
    return venue('8', seq, dup, {{tag::ClOrdID, "abc123-1"}, {tag::ExecID, "abc123-e" + std::to_string(seq)},
                                 {tag::ExecType, "F"}, {tag::OrdStatus, "1"}, {tag::Symbol, "ALFA"},
                                 {tag::Side, "1"}, {tag::OrderQty, "10"}, {tag::Price, "100.0000"},
                                 {tag::LastQty, "1"}, {tag::LastPx, "100.0000"}});
  }
  static void deliver(Session& session, const std::string& wire) { session.on_message(Message(wire)); }

  Context ctx_;
  RecordingIo io_;
};

TEST_F(FixSessionTest, BecomesActiveOnlyAfterATestRequestRoundTrip) {
  Session session(ctx_, io_, "CEG", "SIMEX", 0, 1);
  session.on_connected();
  EXPECT_EQ(io_.last().type(), 'A');
  deliver(session, venue('A', 1));
  EXPECT_EQ(io_.last().type(), '1');
  EXPECT_FALSE(session.send_order({0, Side::Buy, 10, 1'000'000, 0}));

  deliver(session, venue('0', 2, false, {{tag::TestReqID, std::string(io_.last().get(tag::TestReqID))}}));
  EXPECT_EQ(session.state(), FixState::Active);
  EXPECT_TRUE(session.send_order({0, Side::Buy, 10, 1'000'000, 0}));
  EXPECT_EQ(io_.last().get(tag::ClOrdID), "abc123-3");
}

TEST_F(FixSessionTest, RequestsAGapAndHandsOverEveryMissedFillOnceAndInOrder) {
  Session session(ctx_, io_, "CEG", "SIMEX", 4, 501);  // restarted: 4 processed, venue is at 8
  session.on_connected();
  deliver(session, venue('A', 8));
  EXPECT_EQ(session.state(), FixState::Recovering);
  EXPECT_EQ(io_.last().type(), '2');
  EXPECT_EQ(io_.last().number(tag::BeginSeqNo), 5U);

  for (std::uint32_t seq : {5U, 6U, 7U}) deliver(session, fill(seq, true));
  deliver(session, fill(6, true));  // a second replay of the same message
  deliver(session, venue('4', 8, true, {{tag::GapFillFlag, "Y"}, {tag::NewSeqNo, "9"}}));
  deliver(session, venue('0', 9, false, {{tag::TestReqID, std::string(io_.last().get(tag::TestReqID))}}));
  EXPECT_EQ(session.state(), FixState::Active);

  std::vector<std::uint32_t> fills;
  LedgerItem item;
  while (ctx_.ledger.try_pop(item)) {
    if (item.kind == LedgerItem::Kind::Execution) fills.push_back(item.seq);
  }
  EXPECT_EQ(fills, (std::vector<std::uint32_t>{5, 6, 7}));
}

TEST_F(FixSessionTest, AnswersAResendRequestWithAGapFillInsteadOfOldOrders) {
  Session session(ctx_, io_, "CEG", "SIMEX", 0, 501);
  session.on_connected();
  deliver(session, venue('A', 1));
  io_.sent.clear();
  deliver(session, venue('2', 2, false, {{tag::BeginSeqNo, "12"}, {tag::EndSeqNo, "0"}}));
  const Message gap_fill(io_.sent.front());
  EXPECT_EQ(gap_fill.type(), '4');
  EXPECT_EQ(gap_fill.seq(), 12U);
  EXPECT_EQ(gap_fill.number(tag::NewSeqNo), 503U);
}

}  // namespace
}  // namespace ceg::fix
