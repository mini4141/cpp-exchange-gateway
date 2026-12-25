#pragma once
// Latency histogram with fixed exponential buckets. One writer, any number of readers.
#include <array>
#include <atomic>
#include <cstdint>

namespace ceg {

class LatencyHistogram {
 public:
  static constexpr std::size_t kBuckets = 54;
  using Counts = std::array<std::uint64_t, kBuckets + 1>;

  // Upper bounds in nanoseconds: 1 us growing by 25% per bucket up to about 137 ms.
  static constexpr std::array<double, kBuckets> bounds() {
    std::array<double, kBuckets> out{};
    double bound = 1'000.0;
    for (auto& value : out) {
      value = bound;
      bound *= 1.25;
    }
    return out;
  }

  void observe(std::int64_t ns) noexcept {
    static constexpr auto kBounds = bounds();
    std::size_t index = 0;
    while (index < kBuckets && static_cast<double>(ns) > kBounds[index]) ++index;
    counts_[index].fetch_add(1, std::memory_order_relaxed);
    sum_ns_.fetch_add(static_cast<std::uint64_t>(ns), std::memory_order_relaxed);
  }

  [[nodiscard]] Counts snapshot() const noexcept {
    Counts out{};
    for (std::size_t i = 0; i < out.size(); ++i) out[i] = counts_[i].load(std::memory_order_relaxed);
    return out;
  }
  [[nodiscard]] std::uint64_t sum_ns() const noexcept { return sum_ns_.load(std::memory_order_relaxed); }

  [[nodiscard]] static std::uint64_t total(const Counts& counts) noexcept {
    std::uint64_t sum = 0;
    for (auto value : counts) sum += value;
    return sum;
  }

  // Linear interpolation inside the bucket that holds the quantile. Returns nanoseconds.
  [[nodiscard]] static double quantile(const Counts& counts, double q) noexcept {
    constexpr auto kBounds = bounds();
    const auto count = total(counts);
    if (count == 0) return 0.0;
    const double rank = q * static_cast<double>(count);
    double seen = 0.0;
    for (std::size_t i = 0; i < kBuckets; ++i) {
      const auto here = static_cast<double>(counts[i]);
      if (here > 0 && seen + here >= rank) {
        const double low = i == 0 ? 0.0 : kBounds[i - 1];
        return low + (kBounds[i] - low) * ((rank - seen) / here);
      }
      seen += here;
    }
    return kBounds[kBuckets - 1];
  }

 private:
  std::array<std::atomic<std::uint64_t>, kBuckets + 1> counts_{};
  std::atomic<std::uint64_t> sum_ns_{0};
};

}  // namespace ceg
