#include "gateway/net/market_data_client.hpp"

#include <openssl/ssl.h>

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <boost/system/system_error.hpp>
#include <chrono>
#include <string>

#include "gateway/net/venue_rest.hpp"

namespace ceg::net {
namespace asio = boost::asio;
namespace beast = boost::beast;
namespace websocket = beast::websocket;
using asio::use_awaitable;

MarketDataClient::MarketDataClient(Context& ctx, const Config& config)
    : ctx_(ctx), config_(config), tls_(make_tls_context(config)) {}

void MarketDataClient::run() {
  asio::co_spawn(io_, supervise(), asio::detached);
  io_.run();
}

asio::awaitable<void> MarketDataClient::supervise() {
  asio::steady_timer timer(io_);
  for (;;) {
    std::string reason = "closed";
    try {
      co_await session();
    } catch (const boost::system::system_error& error) {
      reason = error.code().message();  // what() adds the source location of the Boost header
    } catch (const std::exception& error) {
      reason = error.what();
    }
    if (ctx_.md_connected.exchange(false)) {
      publish(ctx_, ctx_.md_events, "md_disconnected", R"("reason":"{}")", json_text(reason));
    }
    timer.expires_after(std::chrono::milliseconds(500));
    co_await timer.async_wait(use_awaitable);
  }
}

asio::awaitable<void> MarketDataClient::session() {
  asio::ip::tcp::resolver resolver(io_);
  const auto endpoints =
      co_await resolver.async_resolve(config_.venue_host, config_.venue_port, use_awaitable);
  websocket::stream<beast::ssl_stream<beast::tcp_stream>> ws(io_, tls_);
  auto& tcp = beast::get_lowest_layer(ws);
  tcp.expires_after(std::chrono::seconds(5));
  co_await tcp.async_connect(endpoints, use_awaitable);
  tcp.socket().set_option(asio::ip::tcp::no_delay(true));
  if (SSL_set_tlsext_host_name(ws.next_layer().native_handle(), config_.venue_host.c_str()) != 1) {
    throw std::runtime_error("cannot set the TLS server name");
  }
  co_await ws.next_layer().async_handshake(asio::ssl::stream_base::client, use_awaitable);
  tcp.expires_never();  // from here the WebSocket keep-alive detects a dead peer
  auto timeout = websocket::stream_base::timeout::suggested(beast::role_type::client);
  timeout.idle_timeout = std::chrono::seconds(10);
  ws.set_option(timeout);
  co_await ws.async_handshake(config_.venue_host, "/md", use_awaitable);

  tracker_.reset();
  ctx_.md_connected = true;
  const auto connects = ctx_.counters.md_connects.fetch_add(1) + 1;
  publish(ctx_, ctx_.md_events, "md_connected", R"("connects":{})", connects);

  beast::flat_buffer buffer;
  buffer.reserve(4096);
  for (;;) {
    co_await ws.async_read(buffer, use_awaitable);
    const auto received = now_ns();
    const std::string_view text(static_cast<const char*>(buffer.data().data()), buffer.size());
    if (auto tick = parse_tick(text)) {
      tick->received_ns = received;
      const auto missing = tracker_.observe(tick->seq);
      on_tick(*tick);
      if (missing > 0) {
        ctx_.counters.md_gaps.fetch_add(1, std::memory_order_relaxed);
        publish(ctx_, ctx_.md_events, "md_gap", R"("missing":{},"at":{})", missing, tick->seq);
        static constexpr std::string_view kResync = R"({"type":"resync"})";
        co_await ws.async_write(asio::buffer(kResync), use_awaitable);
      }
    }
    buffer.consume(buffer.size());
  }
}

void MarketDataClient::on_tick(Tick tick) {
  ctx_.counters.ticks.fetch_add(1, std::memory_order_relaxed);
  auto& book = ctx_.books[tick.instrument];
  book.bid.store(tick.bid, std::memory_order_relaxed);
  book.ask.store(tick.ask, std::memory_order_relaxed);
  book.bid_qty.store(tick.bid_qty, std::memory_order_relaxed);
  book.ask_qty.store(tick.ask_qty, std::memory_order_relaxed);
  // A full queue means the strategy is behind; the next tick replaces this one anyway.
  (void)ctx_.ticks.try_push(tick);
}

}  // namespace ceg::net
