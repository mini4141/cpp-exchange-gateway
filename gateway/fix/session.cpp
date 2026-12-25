#include "gateway/fix/session.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <utility>

namespace ceg::fix {

FixedString<24> make_cl_ord_id(std::string_view venue_session, std::uint32_t seq) noexcept {
  std::array<char, 24> text{};
  const auto prefix = std::min<std::size_t>(venue_session.size(), 12);
  std::copy_n(venue_session.data(), prefix, text.data());
  text[prefix] = '-';
  const auto end = std::to_chars(text.data() + prefix + 1, text.data() + text.size(), seq).ptr;
  return FixedString<24>({text.data(), static_cast<std::size_t>(end - text.data())});
}

Session::Session(Context& ctx, SessionIo& io, std::string sender, std::string target,
                 std::uint32_t last_in_seq, std::uint32_t next_out_seq)
    : ctx_(ctx), io_(io), sender_(std::move(sender)), target_(std::move(target)),
      expected_in_(last_in_seq + 1), next_out_(next_out_seq) {
  ctx_.in_seq = last_in_seq;
  ctx_.out_seq = next_out_ - 1;
}

void Session::set_state(FixState state) {
  state_ = state;
  ctx_.fix_state.store(state, std::memory_order_release);
}

void Session::send(Encoder& encoder) {
  io_.send(encoder.finish());
  last_sent_ms_ = wall_ms();
  ctx_.out_seq.store(next_out_ - 1, std::memory_order_relaxed);
  reserve_if_needed();
}

void Session::reserve_if_needed() {
  const auto reserved = ctx_.out_reserved.load(std::memory_order_acquire);
  if (next_out_ + kReserveBlock / 2 <= reserved || reserve_requested_ > reserved) return;
  LedgerItem item;
  item.kind = LedgerItem::Kind::ReserveOut;
  item.seq = reserve_requested_ = std::max(reserved, next_out_) + kReserveBlock;
  push_blocking(ctx_.ledger, item);
}

void Session::on_connected() {
  last_received_ms_ = wall_ms();
  recovery_target_ = 0;
  set_state(FixState::LogonSent);
  publish(ctx_, ctx_.fix_events, "fix_logon_sent", R"("last_in":{},"next_out":{})", expected_in_ - 1,
          next_out_);
  auto m = begin('A');
  m.field(tag::EncryptMethod, "0").field(tag::HeartBtInt, kHeartbeatMs / 1000);
  send(m);
}

void Session::on_disconnected() {
  if (state_ != FixState::Disconnected) {
    publish(ctx_, ctx_.fix_events, "fix_disconnected", R"("last_in":{})", expected_in_ - 1);
  }
  set_state(FixState::Disconnected);
}

void Session::on_timer(std::int64_t now) {
  if (state_ == FixState::Disconnected) return;
  if (now - last_received_ms_ > 3 * kHeartbeatMs) {
    io_.disconnect("no message for three heartbeat intervals");
    return;
  }
  // The venue drops a TestRequest that arrives while it still waits for our gap fill: ask again.
  if (state_ == FixState::Recovering && now - sync_sent_ms_ > 1'000) request_sync();
  if (now - last_sent_ms_ >= kHeartbeatMs) {
    auto m = begin('0');
    send(m);
  }
}

bool Session::send_order(const OrderRequest& order) {
  if (state_ != FixState::Active || next_out_ > ctx_.out_reserved.load(std::memory_order_acquire)) {
    return false;
  }
  const auto seq = next_out_++;
  LedgerItem item;
  item.kind = LedgerItem::Kind::OrderSent;
  auto& e = item.execution;
  e.cl_ord_id = make_cl_ord_id(ctx_.venue_session, seq);
  e.instrument = order.instrument;
  e.side = order.side;
  e.order_qty = order.qty;
  e.price = order.price;
  e.at_ms = wall_ms();
  push_blocking(ctx_.ledger, item);

  Encoder m('D', sender_, target_, seq, e.at_ms);
  m.field(tag::ClOrdID, e.cl_ord_id.view())
      .field(tag::Symbol, ctx_.symbol(order.instrument))
      .field(tag::Side, order.side == Side::Buy ? "1" : "2")
      .timestamp(tag::TransactTime, e.at_ms)
      .field(tag::OrderQty, static_cast<std::int64_t>(order.qty))
      .field(tag::OrdType, "2")
      .price(tag::Price, order.price)
      .field(tag::TimeInForce, "0");
  send(m);
  return true;
}

void Session::on_message(const Message& message) {
  last_received_ms_ = wall_ms();
  const auto type = message.type();
  const auto seq = message.seq();

  // Answered even above a gap; otherwise both sides could wait for each other forever.
  if (type == '2') answer_resend(message);

  if (seq > expected_in_) {
    if (type == 'A') ctx_.counters.fix_logons.fetch_add(1, std::memory_order_relaxed);
    if (recovery_target_ == 0) {
      ctx_.counters.fix_gaps.fetch_add(1, std::memory_order_relaxed);
      recovery_from_ = expected_in_;
      recovery_target_ = seq;
      set_state(FixState::Recovering);
      publish(ctx_, ctx_.fix_events, "fix_gap_detected", R"("expected":{},"received":{})", expected_in_,
              seq);
      request_resend();
    }
    recovery_target_ = std::max(recovery_target_, seq);
    return;
  }
  if (type == '4') {
    on_sequence_reset(message);
    return;
  }
  if (seq < expected_in_) {
    // A replay of something already processed is normal. A low number without the flag means the
    // venue restarted its session, and the process starts over with the new session id.
    if (!message.flag(tag::PossDupFlag)) io_.fatal("sequence number too low");
    return;
  }
  if (message.flag(tag::PossDupFlag)) ctx_.counters.fix_replayed.fetch_add(1, std::memory_order_relaxed);
  on_in_sequence(message);
}

void Session::on_in_sequence(const Message& message) {
  const auto type = message.type();
  if (type == '8') {
    if (!on_execution(message)) return;
    ++expected_in_;
    ctx_.in_seq.store(expected_in_ - 1, std::memory_order_relaxed);
  } else {
    advance_to(expected_in_ + 1);
  }
  finish_recovery_if_caught_up();

  if (type == 'A') {
    ctx_.counters.fix_logons.fetch_add(1, std::memory_order_relaxed);
    set_state(FixState::Recovering);
    request_sync();
  } else if (type == '1') {
    auto m = begin('0');
    m.field(tag::TestReqID, message.get(tag::TestReqID));
    send(m);
  } else if (type == '0' && state_ == FixState::Recovering && recovery_target_ == 0 &&
             message.number(tag::TestReqID) == sync_id_) {
    activate();
  } else if (type == '5') {
    io_.disconnect("venue logged out");
  }
}

void Session::on_sequence_reset(const Message& message) {
  const auto next = message.number(tag::NewSeqNo);
  if (next > expected_in_) advance_to(next);
  finish_recovery_if_caught_up();
}

void Session::advance_to(std::uint32_t next_expected) {
  expected_in_ = next_expected;
  ctx_.in_seq.store(expected_in_ - 1, std::memory_order_relaxed);
  LedgerItem item;
  item.kind = LedgerItem::Kind::SeqAdvance;
  item.seq = expected_in_ - 1;
  push_blocking(ctx_.ledger, item);
}

void Session::finish_recovery_if_caught_up() {
  if (recovery_target_ == 0 || expected_in_ <= recovery_target_) return;
  publish(ctx_, ctx_.fix_events, "fix_gap_filled", R"("from":{},"to":{},"messages":{})", recovery_from_,
          expected_in_ - 1, expected_in_ - recovery_from_);
  recovery_target_ = 0;
  request_sync();
}

void Session::activate() {
  // Orders still queued were priced before the interruption. Drop them, then let the strategy and
  // the ledger settle orders the venue never acknowledged.
  OrderRequest stale;
  while (ctx_.orders.try_pop(stale)) ctx_.counters.orders_dropped.fetch_add(1, std::memory_order_relaxed);
  StrategyInput input;
  input.kind = StrategyInput::Kind::SessionSynced;
  push_blocking(ctx_.executions, input);
  LedgerItem item;
  item.kind = LedgerItem::Kind::SessionSynced;
  push_blocking(ctx_.ledger, item);
  set_state(FixState::Active);
  publish(ctx_, ctx_.fix_events, "fix_active", R"("last_in":{},"last_out":{})", expected_in_ - 1,
          next_out_ - 1);
}

void Session::request_resend() {
  auto m = begin('2');
  m.field(tag::BeginSeqNo, expected_in_).field(tag::EndSeqNo, "0");
  send(m);
  publish(ctx_, ctx_.fix_events, "fix_resend_requested", R"("from":{})", expected_in_);
}

void Session::request_sync() {
  sync_sent_ms_ = wall_ms();
  auto m = begin('1');
  sync_id_ = next_out_ - 1;
  m.field(tag::TestReqID, sync_id_);
  send(m);
}

void Session::answer_resend(const Message& message) {
  const auto from = message.number(tag::BeginSeqNo);
  Encoder m('4', sender_, target_, from, wall_ms(), true);
  m.field(tag::GapFillFlag, "Y").field(tag::NewSeqNo, next_out_);
  io_.send(m.finish());
  publish(ctx_, ctx_.fix_events, "fix_gap_fill_sent", R"("from":{},"next":{})", from, next_out_);
  if (state_ == FixState::Active) set_state(FixState::Recovering);
  if (state_ == FixState::Recovering) request_sync();
}

bool Session::on_execution(const Message& message) {
  LedgerItem item;
  item.kind = LedgerItem::Kind::Execution;
  item.seq = expected_in_;
  auto& e = item.execution;
  const auto* instrument = ctx_.find(message.get(tag::Symbol));
  const auto price = parse_price(message.get(tag::Price));
  if (instrument == nullptr || !price || message.get(tag::ExecID).empty()) {
    // Skipping a report could lose a fill, so stop here; the operator sees the reason.
    io_.disconnect("execution report cannot be read");
    return false;
  }
  e.cl_ord_id.assign(message.get(tag::ClOrdID));
  e.exec_id.assign(message.get(tag::ExecID));
  e.instrument = instrument->id;
  e.side = message.get(tag::Side) == "1" ? Side::Buy : Side::Sell;
  e.exec_type = message.get(tag::ExecType).empty() ? '0' : message.get(tag::ExecType).front();
  e.ord_status = message.get(tag::OrdStatus).empty() ? '0' : message.get(tag::OrdStatus).front();
  e.order_qty = to_int<std::int32_t>(message.get(tag::OrderQty)).value_or(0);
  e.price = *price;
  e.last_qty = to_int<std::int32_t>(message.get(tag::LastQty)).value_or(0);
  e.last_price = parse_price(message.get(tag::LastPx)).value_or(0);
  e.at_ms = wall_ms();
  push_blocking(ctx_.ledger, item);
  StrategyInput input;
  input.execution = e;
  push_blocking(ctx_.executions, input);
  return true;
}

}  // namespace ceg::fix
