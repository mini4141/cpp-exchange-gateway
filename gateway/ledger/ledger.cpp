#include "gateway/ledger/ledger.hpp"

#include <chrono>
#include <cstdlib>
#include <format>
#include <thread>
#include <utility>

#include "gateway/core/threading.hpp"
#include "gateway/ledger/order_state.hpp"

namespace ceg {
namespace {
constexpr std::uint32_t kFirstReserve = 500;
constexpr std::int64_t kFeePerUnit = 10;  // 0.0010

const char* side_text(Side side) { return side == Side::Buy ? "buy" : "sell"; }
}  // namespace

std::string format_price(std::int64_t scaled) {
  return std::format("{}{}.{:04}", scaled < 0 ? "-" : "", std::abs(scaled) / kPriceScale,
                     std::abs(scaled) % kPriceScale);
}

Ledger::Ledger(Context& ctx, const std::string& database_url, std::string sender, std::string target)
    : ctx_(ctx), db_(database_url), sender_(std::move(sender)), target_(std::move(target)) {}

void Ledger::transaction(const std::function<void()>& body) {
  for (;;) {
    try {
      if (!db_.connected()) db_.connect();
      db_.query("BEGIN ISOLATION LEVEL SERIALIZABLE");
      body();
      db_.query("COMMIT");
      return;
    } catch (const DatabaseError& error) {
      db_.rollback();
      if (error.retryable()) {
        ctx_.counters.serialization_retries.fetch_add(1, std::memory_order_relaxed);
        continue;
      }
      if (db_.connected()) throw;  // a constraint refused the data: stop instead of guessing
      publish(ctx_, ctx_.ledger_events, "ledger_reconnect", R"("reason":"database connection lost")");
      std::this_thread::sleep_for(std::chrono::seconds(1));
    }
  }
}

RestoredState Ledger::restore() {
  RestoredState state;
  transaction([&] {
    state = {};
    // Numbers up to the old out_seq may have been used before a crash, so start above it.
    const auto session = db_.query(
        "INSERT INTO fix_sessions AS s (sender, target, venue_session, out_seq) VALUES ($1, $2, $3, $4) "
        "ON CONFLICT (sender, target, venue_session) DO UPDATE SET out_seq = s.out_seq + $4, updated_at = now() "
        "RETURNING in_seq, out_seq",
        {sender_, target_, ctx_.venue_session, std::to_string(kFirstReserve)});
    state.last_in_seq = static_cast<std::uint32_t>(session.number(0, 0));
    const auto reserved = static_cast<std::uint32_t>(session.number(0, 1));
    state.next_out_seq = reserved - kFirstReserve + 1;
    ctx_.out_reserved.store(reserved, std::memory_order_release);

    // Day orders end with their venue session; one that is over will never report on them again.
    db_.query("UPDATE orders SET state = 'expired', updated_at = now() "
              "WHERE state IN ('pending_new', 'new', 'partially_filled') AND cl_ord_id NOT LIKE $1 || '-%'",
              {ctx_.venue_session});

    const auto positions = db_.query(
        "SELECT o.instrument_id, sum(CASE o.side WHEN 'buy' THEN f.qty ELSE -f.qty END) "
        "FROM fills f JOIN orders o USING (cl_ord_id) GROUP BY 1");
    for (int i = 0; i < positions.rows(); ++i) {
      state.positions.emplace_back(static_cast<std::uint16_t>(positions.number(i, 0)), positions.number(i, 1));
    }
    const auto open = db_.query(
        "SELECT instrument_id, side FROM orders "
        "WHERE state IN ('new', 'partially_filled') AND cl_ord_id LIKE $1 || '-%'",
        {ctx_.venue_session});
    for (int i = 0; i < open.rows(); ++i) {
      state.open_orders.emplace_back(static_cast<std::uint16_t>(open.number(i, 0)),
                                     open.get(i, 1) == "buy" ? Side::Buy : Side::Sell);
    }
    state.kill_switch = db_.query("SELECT kill_switch FROM gateway_controls").get(0, 0) == "t";
  });
  for (const auto& [instrument, qty] : state.positions) ctx_.positions[instrument] = qty;
  return state;
}

void Ledger::advance_in_seq(std::uint32_t seq) {
  db_.query("UPDATE fix_sessions SET in_seq = greatest(in_seq, $4), updated_at = now() "
            "WHERE sender = $1 AND target = $2 AND venue_session = $3",
            {sender_, target_, ctx_.venue_session, std::to_string(seq)});
}

void Ledger::book_execution(const LedgerItem& item, bool& duplicate) {
  const auto& e = item.execution;
  const std::string id(e.cl_ord_id.view());
  const auto found = db_.query("SELECT state FROM orders WHERE cl_ord_id = $1", {id});
  const auto current = found.rows() == 0 ? OrderState::PendingNew : order_state_from(found.get(0, 0));
  // The order row can be missing when the gateway died between sending the order and storing it.
  // The report carries everything needed to create it.
  db_.query("INSERT INTO orders (cl_ord_id, instrument_id, side, qty, price, state) "
            "VALUES ($1, $2, $3, $4, $5, $6) "
            "ON CONFLICT (cl_ord_id) DO UPDATE SET state = excluded.state, updated_at = now()",
            {id, std::to_string(e.instrument), side_text(e.side), std::to_string(e.order_qty),
             format_price(e.price), std::string(to_string(next_state(current, e.ord_status)))});
  if (e.is_fill()) {
    const auto fill = db_.query(
        "INSERT INTO fills (exec_id, cl_ord_id, qty, price) VALUES ($1, $2, $3, $4) "
        "ON CONFLICT (exec_id) DO NOTHING RETURNING id",
        {std::string(e.exec_id.view()), id, std::to_string(e.last_qty), format_price(e.last_price)});
    duplicate = fill.rows() == 0;
    if (!duplicate) {
      const auto notional = e.last_price * e.last_qty * (e.side == Side::Buy ? 1 : -1);
      const auto fee = kFeePerUnit * e.last_qty;
      db_.query("INSERT INTO ledger_entries (fill_id, account, amount) VALUES "
                "($1, 'position:' || $2, $3), ($1, 'fees', $4), ($1, 'cash', $5)",
                {std::string(fill.get(0, 0)), std::string(ctx_.symbol(e.instrument)), format_price(notional),
                 format_price(fee), format_price(-notional - fee)});
    }
  }
  advance_in_seq(item.seq);
}

void Ledger::apply(const LedgerItem& item) {
  const auto& e = item.execution;
  switch (item.kind) {
    case LedgerItem::Kind::OrderSent:
      transaction([&] {
        db_.query("INSERT INTO orders (cl_ord_id, instrument_id, side, qty, price, state) "
                  "VALUES ($1, $2, $3, $4, $5, 'pending_new') ON CONFLICT (cl_ord_id) DO NOTHING",
                  {std::string(e.cl_ord_id.view()), std::to_string(e.instrument), side_text(e.side),
                   std::to_string(e.order_qty), format_price(e.price)});
      });
      break;
    case LedgerItem::Kind::Execution: {
      bool duplicate = false;
      transaction([&] {
        duplicate = false;
        book_execution(item, duplicate);
      });
      if (!e.is_fill()) break;
      if (duplicate) {
        ctx_.counters.fills_duplicate.fetch_add(1, std::memory_order_relaxed);
        break;
      }
      ctx_.counters.fills_booked.fetch_add(1, std::memory_order_relaxed);
      ctx_.positions[e.instrument].fetch_add(e.side == Side::Buy ? e.last_qty : -e.last_qty,
                                             std::memory_order_relaxed);
      publish(ctx_, ctx_.ledger_events, "fill_booked",
              R"("execId":"{}","clOrdId":"{}","symbol":"{}","side":"{}","qty":{},"price":"{}")",
              e.exec_id.view(), e.cl_ord_id.view(), ctx_.symbol(e.instrument), side_text(e.side), e.last_qty,
              format_price(e.last_price));
      break;
    }
    case LedgerItem::Kind::SeqAdvance:
      transaction([&] { advance_in_seq(item.seq); });
      break;
    case LedgerItem::Kind::SessionSynced:
      transaction([&] {
        db_.query("UPDATE orders SET state = 'not_received', updated_at = now() "
                  "WHERE state = 'pending_new' AND cl_ord_id LIKE $1 || '-%'",
                  {ctx_.venue_session});
      });
      break;
    case LedgerItem::Kind::ReserveOut:
      transaction([&] {
        db_.query("UPDATE fix_sessions SET out_seq = greatest(out_seq, $4) "
                  "WHERE sender = $1 AND target = $2 AND venue_session = $3",
                  {sender_, target_, ctx_.venue_session, std::to_string(item.seq)});
      });
      ctx_.out_reserved.store(item.seq, std::memory_order_release);
      break;
  }
}

void Ledger::run(const std::atomic<bool>& stop, bool spin) {
  const IdleStrategy idle(spin);
  bool stored_kill_switch = ctx_.kill_switch;
  LedgerItem item;
  while (!stop.load(std::memory_order_relaxed)) {
    // A restart must not quietly turn trading back on.
    if (const bool wanted = ctx_.kill_switch; wanted != stored_kill_switch) {
      transaction([&] { db_.query("UPDATE gateway_controls SET kill_switch = $1", {wanted ? "t" : "f"}); });
      stored_kill_switch = wanted;
    }
    if (ctx_.ledger.try_pop(item)) {
      apply(item);
    } else {
      idle.idle();
    }
  }
}

}  // namespace ceg
