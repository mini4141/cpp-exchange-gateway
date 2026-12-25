#include "gateway/ledger/order_state.hpp"

#include <gtest/gtest.h>

namespace ceg {

TEST(OrderState, FollowsExecutionReportsAndNeverLeavesAFinalState) {
  auto state = OrderState::PendingNew;
  state = next_state(state, '0');
  EXPECT_EQ(state, OrderState::New);
  state = next_state(state, '1');
  EXPECT_EQ(state, OrderState::PartiallyFilled);
  state = next_state(state, '2');
  EXPECT_EQ(state, OrderState::Filled);
  EXPECT_EQ(next_state(state, '0'), OrderState::Filled);
  EXPECT_EQ(order_state_from(to_string(OrderState::Expired)), OrderState::Expired);
}

}  // namespace ceg
