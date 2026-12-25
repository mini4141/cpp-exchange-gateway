#include "gateway/strategy/strategy.hpp"

#include <gtest/gtest.h>

#include <vector>

#include "gateway/net/tick_parser.hpp"

namespace ceg {
namespace {

class StrategyTest : public testing::Test {
 protected:
  StrategyTest() { strategy_.set_instrument({0, FixedString<16>("ALFA"), 100}); }
  std::vector<OrderRequest> tick() {
    std::vector<OrderRequest> orders;
    strategy_.on_tick({1, 0, 1'000'000, 1'000'200, 5, 5, 0}, [&](const OrderRequest& o) {
      orders.push_back(o);
      return true;
    });
    return orders;
  }
  void fill(Side side, std::int32_t qty) {
    StrategyInput input;
    input.execution.side = side;
    input.execution.exec_type = 'F';
    input.execution.ord_status = '2';
    input.execution.last_qty = qty;
    strategy_.on_input(input);
  }

  std::atomic<bool> kill_{false};
  Strategy strategy_{20, 10, kill_};
};

TEST_F(StrategyTest, QuotesBothSidesOfTheMidOnce) {
  const auto orders = tick();
  ASSERT_EQ(orders.size(), 2U);
  EXPECT_EQ(orders[0].price, 1'000'000);
  EXPECT_EQ(orders[1].price, 1'000'200);
  EXPECT_TRUE(tick().empty());  // both slots are taken until the venue reports back
}

TEST_F(StrategyTest, StopsBuyingAtThePositionLimit) {
  strategy_.restore_position(0, 20);
  const auto orders = tick();
  ASSERT_EQ(orders.size(), 1U);
  EXPECT_EQ(orders[0].side, Side::Sell);
  fill(Side::Sell, 10);
  EXPECT_EQ(strategy_.position(0), 10);
}

TEST_F(StrategyTest, KillSwitchStopsNewOrders) {
  kill_ = true;
  EXPECT_TRUE(tick().empty());
}

TEST(MarketDataSequence, CountsMissingMessages) {
  net::SequenceTracker tracker;
  EXPECT_EQ(tracker.observe(100), 0U);
  EXPECT_EQ(tracker.observe(101), 0U);
  EXPECT_EQ(tracker.observe(105), 3U);
}

}  // namespace
}  // namespace ceg
