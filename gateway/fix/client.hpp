#pragma once
// Owns the FIX TCP connection. One thread polls the socket, the order queue and the timers.
#include <array>
#include <atomic>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <cstdint>
#include <string>

#include "gateway/core/config.hpp"
#include "gateway/core/context.hpp"
#include "gateway/fix/session.hpp"

namespace ceg::fix {

class Client final : public SessionIo {
 public:
  Client(Context& ctx, const Config& config, std::uint32_t last_in_seq, std::uint32_t next_out_seq);

  // Runs until stop becomes true.
  void run(const std::atomic<bool>& stop);

  void send(std::string_view bytes) override;
  void disconnect(std::string_view reason) override;
  void fatal(std::string_view reason) override;

 private:
  bool connect();
  void start_read();
  void consume();
  void drain_orders();

  Context& ctx_;
  const Config& config_;
  boost::asio::io_context io_{1};
  boost::asio::ip::tcp::socket socket_{io_};
  Session session_;
  std::array<char, 65536> buffer_{};
  std::size_t used_{0};
  bool connected_{false};
};

}  // namespace ceg::fix
