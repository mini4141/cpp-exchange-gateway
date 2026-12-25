#pragma once
// FIX 4.4 tag=value encoding and decoding on caller-owned buffers. Nothing here allocates.
#include <array>
#include <charconv>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string_view>

#include "gateway/core/types.hpp"

namespace ceg::fix {

inline constexpr char kSoh = '\x01';
inline constexpr std::string_view kBegin = "8=FIX.4.4\x01" "9=";

namespace tag {
inline constexpr int BeginSeqNo = 7, CheckSum = 10, ClOrdID = 11, EndSeqNo = 16, ExecID = 17;
inline constexpr int LastPx = 31, LastQty = 32, MsgSeqNum = 34, MsgType = 35, NewSeqNo = 36;
inline constexpr int OrderQty = 38, OrdStatus = 39, OrdType = 40, PossDupFlag = 43, Price = 44;
inline constexpr int SenderCompID = 49, SendingTime = 52, Side = 54, Symbol = 55, TargetCompID = 56;
inline constexpr int TimeInForce = 59, TransactTime = 60, EncryptMethod = 98, HeartBtInt = 108;
inline constexpr int TestReqID = 112, GapFillFlag = 123, ExecType = 150;
}  // namespace tag

inline std::uint32_t checksum(std::string_view bytes) noexcept {
  std::uint32_t sum = 0;
  for (char c : bytes) sum += static_cast<unsigned char>(c);
  return sum % 256;
}

template <typename Int>
std::optional<Int> to_int(std::string_view text) noexcept {
  Int value{};
  const auto [end, error] = std::from_chars(text.data(), text.data() + text.size(), value);
  if (error != std::errc{} || end != text.data() + text.size()) return std::nullopt;
  return value;
}

// "101.2500" -> 1012500. Digits beyond the fourth decimal are rejected.
inline std::optional<std::int64_t> parse_price(std::string_view text) noexcept {
  const auto dot = text.find('.');
  const auto whole = to_int<std::int64_t>(text.substr(0, dot));
  if (!whole) return std::nullopt;
  std::int64_t fraction = 0;
  if (dot != std::string_view::npos) {
    const auto digits = text.substr(dot + 1);
    if (digits.size() > 4) return std::nullopt;
    for (std::size_t i = 0; i < 4; ++i) {
      const char c = i < digits.size() ? digits[i] : '0';
      if (c < '0' || c > '9') return std::nullopt;
      fraction = fraction * 10 + (c - '0');
    }
  }
  return *whole * kPriceScale + fraction;
}

// Builds one message. BodyLength is written as six digits with leading zeros so that the body can
// be encoded in place and the length patched afterwards.
class Encoder {
 public:
  // The buffer stays uninitialised on purpose: clearing 512 bytes per order is wasted hot-path work.
  // NOLINTNEXTLINE(cppcoreguidelines-pro-type-member-init)
  Encoder(char msg_type, std::string_view sender, std::string_view target, std::uint32_t seq,
          std::int64_t sending_ms, bool poss_dup = false) noexcept {
    raw(kBegin);
    raw("000000\x01");
    body_start_ = size_;
    field(tag::MsgType, std::string_view(&msg_type, 1));
    field(tag::SenderCompID, sender);
    field(tag::TargetCompID, target);
    field(tag::MsgSeqNum, seq);
    if (poss_dup) field(tag::PossDupFlag, "Y");
    timestamp(tag::SendingTime, sending_ms);
  }

  Encoder& field(int tag_number, std::string_view value) noexcept {
    integer(tag_number);
    put('=');
    raw(value);
    put(kSoh);
    return *this;
  }
  Encoder& field(int tag_number, std::int64_t value) noexcept {
    integer(tag_number);
    put('=');
    integer(value);
    put(kSoh);
    return *this;
  }
  Encoder& field(int tag_number, std::uint32_t value) noexcept {
    return field(tag_number, static_cast<std::int64_t>(value));
  }
  Encoder& price(int tag_number, std::int64_t scaled) noexcept {
    integer(tag_number);
    put('=');
    integer(scaled / kPriceScale);
    put('.');
    digits(static_cast<unsigned>(scaled % kPriceScale), 4);
    put(kSoh);
    return *this;
  }
  // YYYYMMDD-HH:MM:SS.sss in UTC, from calendar arithmetic only.
  Encoder& timestamp(int tag_number, std::int64_t wall_ms) noexcept {
    using namespace std::chrono;
    const sys_time<milliseconds> at{milliseconds{wall_ms}};
    const auto day = floor<days>(at);
    const year_month_day date{day};
    const hh_mm_ss time{at - day};
    integer(tag_number);
    put('=');
    digits(static_cast<unsigned>(static_cast<int>(date.year())), 4);
    digits(static_cast<unsigned>(date.month()), 2);
    digits(static_cast<unsigned>(date.day()), 2);
    put('-');
    digits(static_cast<unsigned>(time.hours().count()), 2);
    put(':');
    digits(static_cast<unsigned>(time.minutes().count()), 2);
    put(':');
    digits(static_cast<unsigned>(time.seconds().count()), 2);
    put('.');
    digits(static_cast<unsigned>(time.subseconds().count()), 3);
    put(kSoh);
    return *this;
  }

  // Patches BodyLength, appends CheckSum and returns the wire bytes, valid while *this lives.
  std::string_view finish() noexcept {
    const auto end = size_;
    size_ = kBegin.size();
    digits(static_cast<unsigned>(end - body_start_), 6);
    size_ = end;
    const auto sum = checksum({buffer_.data(), size_});
    raw("10=");
    digits(sum, 3);
    put(kSoh);
    return {buffer_.data(), size_};
  }

 private:
  void put(char c) noexcept {
    if (size_ < buffer_.size()) buffer_[size_++] = c;
  }
  void raw(std::string_view text) noexcept {
    for (char c : text) put(c);
  }
  void integer(std::int64_t value) noexcept {
    std::array<char, 24> text{};
    const auto result = std::to_chars(text.data(), text.data() + text.size(), value);
    raw({text.data(), static_cast<std::size_t>(result.ptr - text.data())});
  }
  void digits(unsigned value, int width) noexcept {
    unsigned divisor = 1;
    for (int i = 1; i < width; ++i) divisor *= 10;
    for (; divisor > 0; divisor /= 10) put(static_cast<char>('0' + value / divisor % 10));
  }

  std::array<char, 512> buffer_;
  std::size_t size_{0};
  std::size_t body_start_{0};
};

// Read-only view over one complete, checksum-verified message.
class Message {
 public:
  explicit Message(std::string_view bytes) noexcept : bytes_(bytes) {}

  [[nodiscard]] std::string_view get(int wanted) const noexcept {
    std::size_t at = 0;
    while (at < bytes_.size()) {
      const auto equals = bytes_.find('=', at);
      if (equals == std::string_view::npos) break;
      const auto end = bytes_.find(kSoh, equals);
      if (end == std::string_view::npos) break;
      if (to_int<int>(bytes_.substr(at, equals - at)) == wanted) {
        return bytes_.substr(equals + 1, end - equals - 1);
      }
      at = end + 1;
    }
    return {};
  }
  [[nodiscard]] char type() const noexcept {
    const auto value = get(tag::MsgType);
    return value.empty() ? '\0' : value.front();
  }
  [[nodiscard]] std::uint32_t seq() const noexcept { return number(tag::MsgSeqNum); }
  [[nodiscard]] std::uint32_t number(int wanted) const noexcept {
    return to_int<std::uint32_t>(get(wanted)).value_or(0);
  }
  [[nodiscard]] bool flag(int wanted) const noexcept { return get(wanted) == "Y"; }

 private:
  std::string_view bytes_;
};

enum class FrameStatus : std::uint8_t { Complete, Incomplete, Corrupt };

struct Frame {
  FrameStatus status{FrameStatus::Incomplete};
  std::size_t size{0};
};

// Finds the first message in a stream buffer and verifies its length and checksum.
inline Frame next_frame(std::string_view buffer) noexcept {
  const auto prefix = buffer.substr(0, kBegin.size());
  if (prefix != kBegin.substr(0, prefix.size())) return {FrameStatus::Corrupt, 0};
  const auto length_end = buffer.find(kSoh, kBegin.size());
  if (length_end == std::string_view::npos) {
    return {buffer.size() > 64 ? FrameStatus::Corrupt : FrameStatus::Incomplete, 0};
  }
  const auto length = to_int<std::size_t>(buffer.substr(kBegin.size(), length_end - kBegin.size()));
  if (!length || *length > 4096) return {FrameStatus::Corrupt, 0};
  constexpr std::size_t kTrailer = 7;  // 10=nnn<SOH>
  const auto body_end = length_end + 1 + *length;
  if (buffer.size() < body_end + kTrailer) return {FrameStatus::Incomplete, 0};
  const auto trailer = buffer.substr(body_end, kTrailer);
  const auto stated = to_int<std::uint32_t>(trailer.substr(3, 3));
  if (!trailer.starts_with("10=") || stated != checksum(buffer.substr(0, body_end))) {
    return {FrameStatus::Corrupt, 0};
  }
  return {FrameStatus::Complete, body_end + kTrailer};
}

}  // namespace ceg::fix
