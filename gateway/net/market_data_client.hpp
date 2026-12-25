#pragma once
#include <boost/asio/awaitable.hpp>
#include <boost/asio/io_context.hpp>
#include <boost/asio/ssl/context.hpp>

#include "gateway/core/config.hpp"
#include "gateway/core/context.hpp"
#include "gateway/net/tick_parser.hpp"

namespace ceg::net {

// TLS WebSocket subscriber. Reconnects by itself and asks for a snapshot when numbers are missing.
class MarketDataClient {
 public:
  MarketDataClient(Context& ctx, const Config& config);
  void run();

 private:
  boost::asio::awaitable<void> supervise();
  boost::asio::awaitable<void> session();
  void on_tick(Tick tick);

  Context& ctx_;
  const Config& config_;
  boost::asio::io_context io_{1};
  boost::asio::ssl::context tls_;
  SequenceTracker tracker_;
};

}  // namespace ceg::net
