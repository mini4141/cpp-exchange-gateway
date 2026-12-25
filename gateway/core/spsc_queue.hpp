#pragma once
// Bounded lock-free queue for exactly one producer thread and one consumer thread.
// Indices are cached on each side so the shared cache lines are touched only when needed.
#include <array>
#include <atomic>
#include <cstddef>
#include <memory>
#include <type_traits>

namespace ceg {

inline constexpr std::size_t kCacheLine = 64;

template <typename T, std::size_t Capacity>
class SpscQueue {
  static_assert((Capacity & (Capacity - 1)) == 0, "capacity must be a power of two");
  static_assert(std::is_trivially_copyable_v<T>, "items are copied without allocating");

 public:
  SpscQueue() : slots_(std::make_unique<std::array<T, Capacity>>()) {}

  // Producer thread only. Returns false when the queue is full.
  bool try_push(const T& item) noexcept {
    const auto tail = tail_.load(std::memory_order_relaxed);
    if (tail - cached_head_ == Capacity) {
      cached_head_ = head_.load(std::memory_order_acquire);
      if (tail - cached_head_ == Capacity) return false;
    }
    (*slots_)[tail & (Capacity - 1)] = item;
    tail_.store(tail + 1, std::memory_order_release);
    return true;
  }

  // Consumer thread only. Returns false when the queue is empty.
  bool try_pop(T& out) noexcept {
    const auto head = head_.load(std::memory_order_relaxed);
    if (head == cached_tail_) {
      cached_tail_ = tail_.load(std::memory_order_acquire);
      if (head == cached_tail_) return false;
    }
    out = (*slots_)[head & (Capacity - 1)];
    head_.store(head + 1, std::memory_order_release);
    return true;
  }

  [[nodiscard]] std::size_t size() const noexcept {
    const auto head = head_.load(std::memory_order_acquire);
    return tail_.load(std::memory_order_acquire) - head;
  }

 private:
  std::unique_ptr<std::array<T, Capacity>> slots_;
  alignas(kCacheLine) std::atomic<std::size_t> head_{0};
  alignas(kCacheLine) std::size_t cached_tail_{0};
  alignas(kCacheLine) std::atomic<std::size_t> tail_{0};
  alignas(kCacheLine) std::size_t cached_head_{0};
};

}  // namespace ceg
