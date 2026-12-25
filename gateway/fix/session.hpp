#pragma once
// FIX session protocol without any socket: bytes in through on_message, bytes out through Io.
//
// Recovery rules
//  * Inbound:  a message above the expected number is dropped and a ResendRequest is sent. The
//              expected number only moves when a message has been handed to the ledger queue.
//  * Outbound: numbers are taken from a range the ledger has already reserved in PostgreSQL, so a
//              restart never reuses one. The venue sees the unused rest as a gap and asks for it;
//              the answer is a SequenceReset-GapFill, because an old order must not be re-sent.
//  * Orders are allowed only after a TestRequest round trip, which proves that both directions
//    have caught up.
#include <cstdint>
#include <string>
#include <string_view>

#include "gateway/core/context.hpp"
#include "gateway/fix/message.hpp"

namespace ceg::fix {

class SessionIo {
 public:
  virtual ~SessionIo() = default;
  virtual void send(std::string_view bytes) = 0;
  virtual void disconnect(std::string_view reason) = 0;
  // The session cannot continue with the state it has; the process must start over.
  virtual void fatal(std::string_view reason) = 0;
};

class Session {
 public:
  Session(Context& ctx, SessionIo& io, std::string sender, std::string target,
          std::uint32_t last_in_seq, std::uint32_t next_out_seq);

  void on_connected();
  void on_disconnected();
  void on_message(const Message& message);
  void on_timer(std::int64_t now_ms);

  // Hot path. False when the order may not be sent now.
  bool send_order(const OrderRequest& order);

  [[nodiscard]] FixState state() const noexcept { return state_; }

 private:
  static constexpr std::uint32_t kReserveBlock = 500;
  static constexpr std::int64_t kHeartbeatMs = 5'000;

  Encoder begin(char type) { return {type, sender_, target_, next_out_++, wall_ms()}; }
  void send(Encoder& encoder);
  void set_state(FixState state);
  void request_resend();
  void request_sync();
  void answer_resend(const Message& message);
  void on_sequence_reset(const Message& message);
  void on_in_sequence(const Message& message);
  bool on_execution(const Message& message);
  void finish_recovery_if_caught_up();
  void activate();
  void advance_to(std::uint32_t next_expected);
  void reserve_if_needed();

  Context& ctx_;
  SessionIo& io_;
  std::string sender_, target_;
  std::uint32_t expected_in_;
  std::uint32_t next_out_;
  std::uint32_t reserve_requested_{0};
  std::uint32_t recovery_from_{0}, recovery_target_{0};
  std::uint32_t sync_id_{0};
  std::int64_t last_sent_ms_{0}, last_received_ms_{0}, sync_sent_ms_{0};
  FixState state_{FixState::Disconnected};
};

// Client order ids are "<venue session>-<outbound sequence number>": unique across restarts.
FixedString<24> make_cl_ord_id(std::string_view venue_session, std::uint32_t seq) noexcept;

}  // namespace ceg::fix
