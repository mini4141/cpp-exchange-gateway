#include "gateway/core/spsc_queue.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <thread>

namespace ceg {

TEST(SpscQueue, KeepsOrderAcrossThreads) {
  constexpr std::uint64_t kItems = 500'000;
  SpscQueue<std::uint64_t, 1024> queue;
  std::jthread producer([&] {
    for (std::uint64_t i = 0; i < kItems; ++i) {
      while (!queue.try_push(i)) std::this_thread::yield();
    }
  });
  for (std::uint64_t expected = 0; expected < kItems; ++expected) {
    std::uint64_t value = 0;
    while (!queue.try_pop(value)) std::this_thread::yield();
    ASSERT_EQ(value, expected);
  }
}

TEST(SpscQueue, RefusesWhenFull) {
  SpscQueue<int, 4> queue;
  for (int i = 0; i < 4; ++i) EXPECT_TRUE(queue.try_push(i));
  EXPECT_FALSE(queue.try_push(4));
}

}  // namespace ceg
