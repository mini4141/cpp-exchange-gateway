// Proves the "no allocation after warm-up" rule by counting every operator new on this thread.
#include <gtest/gtest.h>

#include <cstdlib>
#include <new>

#include "gateway/fix/session.hpp"
#include "gateway/net/tick_parser.hpp"
#include "gateway/strategy/strategy.hpp"

namespace {
thread_local std::size_t allocations = 0;
}

// NOLINTBEGIN(cppcoreguidelines-no-malloc)
void* operator new(std::size_t size) {
  ++allocations;
  if (void* memory = std::malloc(size)) return memory;
  throw std::bad_alloc();
}
void operator delete(void* memory) noexcept { std::free(memory); }
void operator delete(void* memory, std::size_t) noexcept { std::free(memory); }
// NOLINTEND(cppcoreguidelines-no-malloc)

namespace ceg {
namespace {

struct ByteCounter final : fix::SessionIo {
  std::size_t bytes{0};
  void send(std::string_view data) override { bytes += data.size(); }
  void disconnect(std::string_view) override {}
  void fatal(std::string_view) override {}
};

TEST(HotPath, TickToEncodedOrderDoesNotAllocate) {
  Context ctx;
  ctx.venue_session = "abc123";
  ctx.instruments.push_back({3, FixedString<16>("DLTA"), 100});
  ctx.out_reserved = 1'000'000;
  ByteCounter io;
  fix::Session session(ctx, io, "CEG", "SIMEX", 0, 1);
  session.on_connected();
  fix::Encoder logon('A', "SIMEX", "CEG", 1, 0);
  session.on_message(fix::Message(logon.finish()));
  fix::Encoder heartbeat('0', "SIMEX", "CEG", 2, 0);
  heartbeat.field(fix::tag::TestReqID, "2");
  session.on_message(fix::Message(heartbeat.finish()));
  ASSERT_EQ(session.state(), FixState::Active);

  Strategy strategy(100, 10, ctx.kill_switch);
  strategy.set_instrument(ctx.instruments.front());
  const auto before = allocations;
  io.bytes = 0;
  int orders = 0;
  for (int i = 0; i < 1'000; ++i) {
    const auto tick = net::parse_tick(R"({"type":"tick","seq":7,"i":3,"b":1000000,"a":1000200,"bq":5,"aq":4})");
    strategy.on_tick(*tick, [&](const OrderRequest& order) { return ctx.orders.try_push(order); });
    OrderRequest order;
    while (ctx.orders.try_pop(order)) {
      if (session.send_order(order)) ++orders;
      StrategyInput done;
      done.kind = StrategyInput::Kind::OrderDropped;  // frees the slot so the next tick quotes again
      done.execution.instrument = order.instrument;
      done.execution.side = order.side;
      strategy.on_input(done);
    }
    LedgerItem item;
    while (ctx.ledger.try_pop(item)) {}
  }
  EXPECT_EQ(allocations - before, 0U);
  EXPECT_EQ(orders, 2'000);
  EXPECT_GT(io.bytes, 0U);
}

}  // namespace
}  // namespace ceg
