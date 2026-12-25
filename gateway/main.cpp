// Thread layout: market data -> strategy -> FIX -> ledger, plus one admin thread.
//
// The process is crash-only: SIGTERM ends it on the spot, exactly like a kill. There is one way to
// start and it is always the recovery path.
#include <atomic>
#include <csignal>
#include <cstdlib>
#include <format>
#include <iostream>
#include <string_view>
#include <thread>

#include "gateway/core/config.hpp"
#include "gateway/core/context.hpp"
#include "gateway/core/threading.hpp"
#include "gateway/fix/client.hpp"
#include "gateway/ledger/ledger.hpp"
#include "gateway/net/admin_server.hpp"
#include "gateway/net/market_data_client.hpp"
#include "gateway/net/venue_rest.hpp"
#include "gateway/strategy/strategy.hpp"

namespace {

void run_strategy(ceg::Context& ctx, ceg::Strategy& strategy, bool spin) {
  const ceg::IdleStrategy idle(spin);
  ceg::Tick tick;
  ceg::StrategyInput input;
  for (;;) {
    bool worked = false;
    while (ctx.executions.try_pop(input)) {
      strategy.on_input(input);
      worked = true;
    }
    if (ctx.ticks.try_pop(tick)) {
      worked = true;
      if (ctx.fix_state.load(std::memory_order_acquire) == ceg::FixState::Active) {
        strategy.on_tick(tick, [&](const ceg::OrderRequest& order) { return ctx.orders.try_push(order); });
      }
    }
    if (!worked) idle.idle();
  }
}

// Keeps error text (libpq messages contain quotes and newlines) inside one JSON string.
std::string json_text(std::string text) {
  for (char& c : text) {
    if (c == '"' || c == '\\' || static_cast<unsigned char>(c) < 0x20) c = ' ';
  }
  return text;
}

// Any failure on a pipeline thread ends the process; the orchestrator restarts it into recovery.
template <typename Body>
std::jthread start(std::string_view name, std::optional<unsigned> cpu, Body body) {
  return std::jthread([name, cpu, body = std::move(body)]() mutable {
    const bool pinned = ceg::pin_current_thread(cpu);
    std::cerr << std::format(R"({{"level":"info","component":"{}","message":"thread started","pinned":{}}})", name,
                             pinned)
              << std::endl;
    try {
      body();
    } catch (const std::exception& error) {
      std::cerr << std::format(R"({{"level":"fatal","component":"{}","message":"{}"}})", name,
                             json_text(error.what()))
                << std::endl;
      std::_Exit(4);
    }
  });
}

}  // namespace

int main() {
  std::signal(SIGTERM, [](int) { std::_Exit(143); });
  std::signal(SIGINT, [](int) { std::_Exit(130); });
  try {
    const auto config = ceg::Config::from_env();
    auto reference = ceg::net::fetch_reference_data(config);
    ceg::Context ctx;
    ctx.venue_session = std::move(reference.venue_session);
    ctx.instruments = std::move(reference.instruments);

    ceg::Ledger ledger(ctx, config.database_url, config.sender, config.target);
    const auto restored = ledger.restore();
    ctx.kill_switch = restored.kill_switch;

    ceg::Strategy strategy(config.max_position, config.order_qty, ctx.kill_switch);
    for (const auto& instrument : ctx.instruments) strategy.set_instrument(instrument);
    for (const auto& [instrument, qty] : restored.positions) strategy.restore_position(instrument, qty);
    for (const auto& [instrument, side] : restored.open_orders) strategy.restore_open_order(instrument, side);

    std::atomic<bool> stop{false};  // never set here: see the note at the top
    ceg::fix::Client fix(ctx, config, restored.last_in_seq, restored.next_out_seq);
    ceg::net::MarketDataClient market_data(ctx, config);
    ceg::net::AdminServer admin(ctx, config);

    const auto t1 = start("ledger", config.cpu(3), [&] { ledger.run(stop, false); });
    const auto t2 = start("strategy", config.cpu(1), [&] { run_strategy(ctx, strategy, config.spin); });
    const auto t3 = start("fix", config.cpu(2), [&] { fix.run(stop); });
    const auto t4 = start("market_data", config.cpu(0), [&] { market_data.run(); });
    const auto t5 = start("admin", std::nullopt, [&] { admin.run(); });
  } catch (const std::exception& error) {
    std::cerr << std::format(R"({{"level":"fatal","component":"main","message":"{}"}})", json_text(error.what())) << std::endl;
    return 1;
  }
  return 0;
}
