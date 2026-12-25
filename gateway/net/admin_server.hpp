#pragma once
// Health, Prometheus metrics, kill switch and the event WebSocket for the console backend. Its
// thread also writes the structured log, so no pipeline thread ever does console I/O.
#include <array>
#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <cstdint>
#include <deque>
#include <string>

#include "gateway/core/config.hpp"
#include "gateway/core/context.hpp"

namespace ceg::net {

class AdminServer {
 public:
  AdminServer(Context& ctx, const Config& config) : ctx_(ctx), config_(config) {}
  void run();

  [[nodiscard]] std::string metrics() const;

 private:
  boost::asio::awaitable<void> accept_loop();
  boost::asio::awaitable<void> serve(boost::asio::ip::tcp::socket socket);
  boost::asio::awaitable<void> pump();
  void drain(EventQueue& queue);
  [[nodiscard]] std::string snapshot() const;
  [[nodiscard]] std::string health() const;

  Context& ctx_;
  const Config& config_;
  boost::asio::io_context io_{1};
  std::deque<std::string> recent_;    // last events, already formatted as JSON
  std::uint64_t next_event_{0};       // number of the event after recent_.back()
  std::deque<LatencyHistogram::Counts> history_;  // one entry per second, for the live window
  LatencyHistogram::Counts window_{};
};

}  // namespace ceg::net
