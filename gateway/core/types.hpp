#pragma once
// Plain value types that travel between the pipeline threads.
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <string_view>

namespace ceg {

inline constexpr std::size_t kMaxInstruments = 16;
// Prices are integers in units of 0.0001, so no floating point touches money.
inline constexpr std::int64_t kPriceScale = 10'000;

inline std::int64_t now_ns() noexcept {
  return std::chrono::duration_cast<std::chrono::nanoseconds>(
             std::chrono::steady_clock::now().time_since_epoch())
      .count();
}

inline std::int64_t wall_ms() noexcept {
  return std::chrono::duration_cast<std::chrono::milliseconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

// Fixed-capacity string: trivially copyable, never allocates, truncates when too long.
template <std::size_t N>
struct FixedString {
  std::array<char, N> data{};
  std::uint8_t length{0};

  FixedString() = default;
  explicit FixedString(std::string_view text) noexcept { assign(text); }
  void assign(std::string_view text) noexcept {
    length = static_cast<std::uint8_t>(text.size() < N ? text.size() : N);
    std::memcpy(data.data(), text.data(), length);
  }
  [[nodiscard]] std::string_view view() const noexcept { return {data.data(), length}; }
};

enum class Side : std::uint8_t { Buy = 0, Sell = 1 };

struct Tick {
  std::uint64_t seq{0};
  std::uint16_t instrument{0};
  std::int64_t bid{0};
  std::int64_t ask{0};
  std::int32_t bid_qty{0};
  std::int32_t ask_qty{0};
  std::int64_t received_ns{0};
};

struct OrderRequest {
  std::uint16_t instrument{0};
  Side side{Side::Buy};
  std::int32_t qty{0};
  std::int64_t price{0};
  std::int64_t tick_ns{0};
};

struct Execution {
  FixedString<24> cl_ord_id;
  FixedString<24> exec_id;
  std::uint16_t instrument{0};
  Side side{Side::Buy};
  char exec_type{'0'};   // FIX tag 150
  char ord_status{'0'};  // FIX tag 39
  std::int32_t order_qty{0};
  std::int64_t price{0};
  std::int32_t last_qty{0};
  std::int64_t last_price{0};
  std::int64_t at_ms{0};

  [[nodiscard]] bool is_fill() const noexcept { return exec_type == 'F'; }
  [[nodiscard]] bool is_terminal() const noexcept {
    return ord_status == '2' || ord_status == '4' || ord_status == '8' || ord_status == 'C';
  }
};

// FIX thread -> strategy thread.
struct StrategyInput {
  enum class Kind : std::uint8_t { Execution, OrderDropped, SessionSynced };
  Kind kind{Kind::Execution};
  Execution execution;
};

// FIX thread -> ledger thread. in_seq is persisted with the item, in the same transaction.
struct LedgerItem {
  enum class Kind : std::uint8_t { OrderSent, Execution, SeqAdvance, SessionSynced, ReserveOut };
  Kind kind{Kind::SeqAdvance};
  std::uint32_t seq{0};
  Execution execution;
};

// Any thread -> admin thread, which writes the JSON log line and feeds the console.
struct Event {
  std::int64_t at_ms{0};
  std::array<char, 32> type{};
  std::array<char, 300> fields{};  // JSON members without the surrounding braces
};

struct Instrument {
  std::uint16_t id{0};
  FixedString<16> symbol;
  std::int64_t tick_size{1};
};

struct TopOfBook {
  std::atomic<std::int64_t> bid{0};
  std::atomic<std::int64_t> ask{0};
  std::atomic<std::int32_t> bid_qty{0};
  std::atomic<std::int32_t> ask_qty{0};
};

}  // namespace ceg
