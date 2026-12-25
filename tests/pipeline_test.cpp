// The real threads and queues without sockets: market data -> strategy -> FIX session -> venue
// stub and back. Run under AddressSanitizer and ThreadSanitizer by scripts/test-all.sh.
#include <gtest/gtest.h>

#include <atomic>
#include <deque>
#include <string>
#include <thread>

#include "gateway/fix/session.hpp"
#include "gateway/net/tick_parser.hpp"
#include "gateway/strategy/strategy.hpp"

namespace ceg {
namespace {

// Fills every order completely as soon as it is sent.
struct FillingVenue final : fix::SessionIo {
  std::uint32_t seq{0};
  std::deque<std::string> inbox;
  void send(std::string_view bytes) override {
    const fix::Message m(bytes);
    const auto type = m.type();
    if (type == 'A') inbox.emplace_back(fix::Encoder('A', "SIMEX", "CEG", ++seq, 0).finish());
    if (type == '1') {
      fix::Encoder reply('0', "SIMEX", "CEG", ++seq, 0);
      inbox.emplace_back(reply.field(fix::tag::TestReqID, m.get(fix::tag::TestReqID)).finish());
    }
    if (type == 'D') {
      fix::Encoder report('8', "SIMEX", "CEG", ++seq, 0);
      report.field(fix::tag::ClOrdID, m.get(fix::tag::ClOrdID))
          .field(fix::tag::ExecID, "e" + std::to_string(seq))
          .field(fix::tag::ExecType, "F")
          .field(fix::tag::OrdStatus, "2");
      for (int copied : {fix::tag::Symbol, fix::tag::Side, fix::tag::OrderQty, fix::tag::Price}) {
        report.field(copied, m.get(copied));
      }
      report.field(fix::tag::LastQty, m.get(fix::tag::OrderQty)).field(fix::tag::LastPx, m.get(fix::tag::Price));
      inbox.emplace_back(report.finish());
    }
  }
  void disconnect(std::string_view reason) override { FAIL() << reason; }
  void fatal(std::string_view reason) override { FAIL() << reason; }
};

TEST(Pipeline, EveryFillReachesTheLedgerAndThePositionAgrees) {
  Context ctx;
  ctx.venue_session = "abc123";
  ctx.instruments.push_back({0, FixedString<16>("ALFA"), 100});
  ctx.out_reserved = 100'000'000;
  std::atomic<bool> stop{false};
  Strategy strategy(100, 10, ctx.kill_switch);
  strategy.set_instrument(ctx.instruments.front());
  std::int64_t booked = 0;
  std::size_t fills = 0;

  {
    std::jthread market_data([&] {
      std::uint64_t seq = 0;
      while (!stop) {
        auto tick = net::parse_tick(R"({"type":"tick","seq":1,"i":0,"b":1000000,"a":1000200,"bq":5,"aq":4})");
        tick->seq = ++seq;
        tick->received_ns = now_ns();
        if (!ctx.ticks.try_push(*tick)) std::this_thread::yield();
      }
    });
    std::jthread strategy_thread([&] {
      Tick tick;
      StrategyInput input;
      while (!stop) {
        while (ctx.executions.try_pop(input)) strategy.on_input(input);
        if (ctx.ticks.try_pop(tick) && ctx.fix_state == FixState::Active) {
          strategy.on_tick(tick, [&](const OrderRequest& o) { return ctx.orders.try_push(o); });
        }
      }
    });
    std::jthread fix_thread([&] {
      FillingVenue venue;
      fix::Session session(ctx, venue, "CEG", "SIMEX", 0, 1);
      session.on_connected();
      OrderRequest order;
      while (!stop) {
        while (!venue.inbox.empty()) {
          const auto wire = std::move(venue.inbox.front());
          venue.inbox.pop_front();
          session.on_message(fix::Message(wire));
        }
        while (ctx.orders.try_pop(order)) {
          if (session.send_order(order)) ctx.tick_to_order.observe(now_ns() - order.tick_ns);
        }
      }
    });
    LedgerItem item;
    while (fills < 2'000) {
      if (!ctx.ledger.try_pop(item)) {
        std::this_thread::yield();
        continue;
      }
      if (item.kind != LedgerItem::Kind::Execution) continue;
      ++fills;
      booked += item.execution.side == Side::Buy ? item.execution.last_qty : -item.execution.last_qty;
      EXPECT_LE(std::abs(booked), 100);
    }
    stop = true;
    // Keep draining so that no producer blocks on a full queue while it stops.
  }
  LedgerItem item;
  while (ctx.ledger.try_pop(item)) {
    if (item.kind == LedgerItem::Kind::Execution) {
      booked += item.execution.side == Side::Buy ? item.execution.last_qty : -item.execution.last_qty;
    }
  }
  StrategyInput input;
  while (ctx.executions.try_pop(input)) strategy.on_input(input);
  EXPECT_EQ(strategy.position(0), booked);
  EXPECT_GE(LatencyHistogram::total(ctx.tick_to_order.snapshot()), 2'000U);
}

}  // namespace
}  // namespace ceg
