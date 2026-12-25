#include <benchmark/benchmark.h>

#include <atomic>
#include <string>
#include <thread>

#include "gateway/core/spsc_queue.hpp"
#include "gateway/fix/message.hpp"
#include "gateway/net/tick_parser.hpp"
#include "gateway/strategy/strategy.hpp"

namespace {

using namespace ceg;

void encode_order(fix::Encoder& m) {
  m.field(fix::tag::ClOrdID, "ab12cd-1042")
      .field(fix::tag::Symbol, "ALFA")
      .field(fix::tag::Side, "1")
      .timestamp(fix::tag::TransactTime, 1'766'620'800'123)
      .field(fix::tag::OrderQty, std::int64_t{10})
      .field(fix::tag::OrdType, "2")
      .price(fix::tag::Price, 1'012'500)
      .field(fix::tag::TimeInForce, "0");
}

void BM_FixEncodeNewOrder(benchmark::State& state) {
  for (auto _ : state) {
    fix::Encoder m('D', "CEG", "SIMEX", 1042, 1'766'620'800'123);
    encode_order(m);
    benchmark::DoNotOptimize(m.finish().data());
  }
}
BENCHMARK(BM_FixEncodeNewOrder);

void BM_FixFrameAndDecode(benchmark::State& state) {
  fix::Encoder m('D', "CEG", "SIMEX", 1042, 1'766'620'800'123);
  encode_order(m);
  const std::string wire(m.finish());
  for (auto _ : state) {
    const auto frame = fix::next_frame(wire);
    const fix::Message message(std::string_view(wire).substr(0, frame.size));
    benchmark::DoNotOptimize(message.seq());
    benchmark::DoNotOptimize(fix::parse_price(message.get(fix::tag::Price)));
  }
}
BENCHMARK(BM_FixFrameAndDecode);

void BM_ParseTick(benchmark::State& state) {
  const std::string text = R"({"type":"tick","seq":123456,"i":3,"b":1000000,"a":1000200,"bq":50,"aq":40})";
  for (auto _ : state) benchmark::DoNotOptimize(net::parse_tick(text));
}
BENCHMARK(BM_ParseTick);

void BM_StrategyOnTick(benchmark::State& state) {
  std::atomic<bool> kill{false};
  Strategy strategy(100, 10, kill);
  strategy.set_instrument({0, FixedString<16>("ALFA"), 100});
  const Tick tick{1, 0, 1'000'000, 1'000'200, 5, 5, 0};
  for (auto _ : state) {
    strategy.on_tick(tick, [](const OrderRequest& order) {
      benchmark::DoNotOptimize(&order);
      return false;  // keeps the slot free, so every tick computes both quotes
    });
  }
}
BENCHMARK(BM_StrategyOnTick);

void BM_QueuePushPop(benchmark::State& state) {
  SpscQueue<Tick, 1024> queue;
  Tick tick;
  for (auto _ : state) {
    benchmark::DoNotOptimize(queue.try_push(tick));
    benchmark::DoNotOptimize(queue.try_pop(tick));
  }
}
BENCHMARK(BM_QueuePushPop);

// One item to another thread and back, i.e. two cross-core hand-overs.
void BM_QueueRoundTripBetweenThreads(benchmark::State& state) {
  SpscQueue<std::int64_t, 1024> there;
  SpscQueue<std::int64_t, 1024> back;
  std::atomic<bool> stop{false};
  std::jthread echo([&] {
    std::int64_t value = 0;
    while (!stop.load(std::memory_order_relaxed)) {
      if (there.try_pop(value)) (void)back.try_push(value);
    }
  });
  std::int64_t value = 0;
  for (auto _ : state) {
    (void)there.try_push(value);
    while (!back.try_pop(value)) {}
  }
  stop = true;
}
BENCHMARK(BM_QueueRoundTripBetweenThreads)->UseRealTime();

}  // namespace
