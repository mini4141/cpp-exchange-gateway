#pragma once
// Everything the pipeline threads share: the queues between them and the atomics they publish.
#include <algorithm>
#include <array>
#include <atomic>
#include <format>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "gateway/core/histogram.hpp"
#include "gateway/core/spsc_queue.hpp"
#include "gateway/core/types.hpp"

namespace ceg {

enum class FixState : std::uint8_t { Disconnected = 0, LogonSent = 1, Recovering = 2, Active = 3 };

inline std::string_view to_string(FixState state) noexcept {
  switch (state) {
    case FixState::LogonSent: return "logon_sent";
    case FixState::Recovering: return "recovering";
    case FixState::Active: return "active";
    default: return "disconnected";
  }
}

struct Counters {
  std::atomic<std::uint64_t> ticks{0}, md_gaps{0}, md_connects{0};
  std::atomic<std::uint64_t> orders_sent{0}, orders_dropped{0};
  std::atomic<std::uint64_t> fix_gaps{0}, fix_replayed{0}, fix_logons{0};
  std::atomic<std::uint64_t> fills_booked{0}, fills_duplicate{0}, serialization_retries{0};
  std::atomic<std::uint64_t> events_lost{0};
};

using EventQueue = SpscQueue<Event, 1024>;

struct Context {
  std::string venue_session;
  std::vector<Instrument> instruments;

  // One producer and one consumer each.
  SpscQueue<Tick, 8192> ticks;                  // market data -> strategy
  SpscQueue<OrderRequest, 1024> orders;         // strategy -> FIX
  SpscQueue<StrategyInput, 4096> executions;    // FIX -> strategy
  SpscQueue<LedgerItem, 65536> ledger;          // FIX -> ledger
  EventQueue md_events, fix_events, ledger_events;  // each thread -> admin

  std::array<TopOfBook, kMaxInstruments> books;
  std::array<std::atomic<std::int64_t>, kMaxInstruments> positions{};
  std::atomic<bool> kill_switch{false};
  std::atomic<bool> md_connected{false};
  std::atomic<FixState> fix_state{FixState::Disconnected};
  std::atomic<std::uint32_t> in_seq{0}, out_seq{0};
  std::atomic<std::uint32_t> out_reserved{0};  // highest outbound sequence number safe to use
  LatencyHistogram tick_to_order;
  Counters counters;

  [[nodiscard]] const Instrument* find(std::string_view symbol) const noexcept {
    const auto it = std::ranges::find_if(
        instruments, [&](const Instrument& i) { return i.symbol.view() == symbol; });
    return it == instruments.end() ? nullptr : &*it;
  }
  [[nodiscard]] std::string_view symbol(std::uint16_t id) const noexcept {
    for (const auto& i : instruments) {
      if (i.id == id) return i.symbol.view();
    }
    return "?";
  }
};

// Makes error text safe inside a JSON string: no quotes, backslashes or control characters, and
// short enough that the event buffer never cuts the closing quote off.
inline std::string json_text(std::string_view text) {
  std::string out(text.substr(0, 160));
  for (char& c : out) {
    if (c == '"' || c == '\\' || static_cast<unsigned char>(c) < 0x20) c = ' ';
  }
  return out;
}

// Used on rare paths only (session changes, booked fills), never per tick.
template <typename... Args>
void publish(Context& ctx, EventQueue& queue, std::string_view type,
             std::format_string<Args...> fields, Args&&... args) {
  Event event;
  event.at_ms = wall_ms();
  std::copy_n(type.data(), std::min(type.size(), event.type.size() - 1), event.type.data());
  std::format_to_n(event.fields.data(), event.fields.size() - 1, fields, std::forward<Args>(args)...);
  if (!queue.try_push(event)) ctx.counters.events_lost.fetch_add(1, std::memory_order_relaxed);
}

// For items that must not be lost: a full queue slows the producer down instead.
template <typename Queue, typename Item>
void push_blocking(Queue& queue, const Item& item) {
  while (!queue.try_push(item)) std::this_thread::yield();
}

}  // namespace ceg
