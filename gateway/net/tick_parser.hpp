#pragma once
// Reads {"type":"tick","seq":1,"i":3,"b":1000000,"a":1000200,"bq":50,"aq":40} in one pass without
// allocating. Members may come in any order; unknown ones are ignored.
#include <charconv>
#include <optional>
#include <string_view>

#include "gateway/core/types.hpp"

namespace ceg::net {

inline std::optional<Tick> parse_tick(std::string_view text) noexcept {
  Tick tick;
  unsigned seen = 0;
  std::size_t at = 0;
  while ((at = text.find('"', at)) != std::string_view::npos) {
    const auto key_end = text.find('"', at + 1);
    if (key_end == std::string_view::npos || key_end + 1 >= text.size()) break;
    const auto key = text.substr(at + 1, key_end - at - 1);
    at = key_end + 1;
    if (text[at] != ':') continue;
    std::int64_t value = 0;
    const auto [end, error] = std::from_chars(text.data() + at + 1, text.data() + text.size(), value);
    if (error != std::errc{}) continue;
    at = static_cast<std::size_t>(end - text.data());
    if (key == "seq") { tick.seq = static_cast<std::uint64_t>(value); seen |= 1U; }
    else if (key == "i") { tick.instrument = static_cast<std::uint16_t>(value); seen |= 2U; }
    else if (key == "b") { tick.bid = value; seen |= 4U; }
    else if (key == "a") { tick.ask = value; seen |= 8U; }
    else if (key == "bq") { tick.bid_qty = static_cast<std::int32_t>(value); }
    else if (key == "aq") { tick.ask_qty = static_cast<std::int32_t>(value); }
  }
  if (seen != 15U || tick.instrument >= kMaxInstruments || tick.bid <= 0 || tick.ask < tick.bid) {
    return std::nullopt;
  }
  return tick;
}

// Detects missing market data numbers. The first message of a connection sets the baseline.
class SequenceTracker {
 public:
  void reset() noexcept { last_ = 0; }
  // Returns how many messages are missing before this one.
  std::uint64_t observe(std::uint64_t seq) noexcept {
    const auto missing = last_ != 0 && seq > last_ + 1 ? seq - last_ - 1 : 0;
    if (seq > last_) last_ = seq;
    return missing;
  }

 private:
  std::uint64_t last_{0};
};

}  // namespace ceg::net
