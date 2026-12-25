#include "gateway/fix/client.hpp"

#include <boost/asio/buffer.hpp>
#include <boost/asio/connect.hpp>
#include <boost/asio/write.hpp>
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <thread>

#include "gateway/core/threading.hpp"

namespace ceg::fix {
namespace asio = boost::asio;

Client::Client(Context& ctx, const Config& config, std::uint32_t last_in_seq, std::uint32_t next_out_seq)
    : ctx_(ctx), config_(config),
      session_(ctx, *this, config.sender, config.target, last_in_seq, next_out_seq) {}

bool Client::connect() {
  boost::system::error_code error;
  asio::ip::tcp::resolver resolver(io_);
  const auto endpoints = resolver.resolve(config_.venue_host, config_.fix_port, error);
  if (error) return false;
  socket_ = asio::ip::tcp::socket(io_);
  asio::connect(socket_, endpoints, error);
  if (error) return false;
  socket_.set_option(asio::ip::tcp::no_delay(true), error);  // NOLINT(bugprone-unused-return-value): only slower
  used_ = 0;
  connected_ = true;
  start_read();
  session_.on_connected();
  return true;
}

void Client::send(std::string_view bytes) {
  if (!connected_) return;
  boost::system::error_code error;
  asio::write(socket_, asio::buffer(bytes), error);
  if (error) disconnect(error.message());
}

void Client::disconnect(std::string_view reason) {
  if (!connected_) return;
  connected_ = false;
  publish(ctx_, ctx_.fix_events, "fix_connection_closed", R"("reason":"{}")", json_text(reason));
  boost::system::error_code ignored;
  socket_.close(ignored);  // NOLINT(bugprone-unused-return-value): closing is best effort
}

void Client::fatal(std::string_view reason) {
  // Crash-only: the start-up path is the only recovery path, so it is the one that gets tested.
  std::cerr << R"({"level":"fatal","component":"fix","message":")" << reason << "\"}\n";
  std::_Exit(3);
}

void Client::start_read() {
  socket_.async_read_some(asio::buffer(buffer_.data() + used_, buffer_.size() - used_),
                          [this](const boost::system::error_code& error, std::size_t size) {
                            if (error == asio::error::operation_aborted) return;
                            if (error) {
                              disconnect(error.message());
                              return;
                            }
                            used_ += size;
                            consume();
                            if (connected_) start_read();
                          });
}

void Client::consume() {
  std::size_t at = 0;
  while (connected_) {
    const std::string_view rest(buffer_.data() + at, used_ - at);
    const auto frame = next_frame(rest);
    if (frame.status == FrameStatus::Corrupt) {
      disconnect("corrupt frame");
      return;
    }
    if (frame.status == FrameStatus::Incomplete) break;
    session_.on_message(Message(rest.substr(0, frame.size)));
    at += frame.size;
  }
  std::memmove(buffer_.data(), buffer_.data() + at, used_ - at);
  used_ -= at;
}

void Client::drain_orders() {
  OrderRequest order;
  while (ctx_.orders.try_pop(order)) {
    if (session_.send_order(order)) {
      ctx_.tick_to_order.observe(now_ns() - order.tick_ns);
      ctx_.counters.orders_sent.fetch_add(1, std::memory_order_relaxed);
      continue;
    }
    StrategyInput dropped;
    dropped.kind = StrategyInput::Kind::OrderDropped;
    dropped.execution.instrument = order.instrument;
    dropped.execution.side = order.side;
    push_blocking(ctx_.executions, dropped);
    ctx_.counters.orders_dropped.fetch_add(1, std::memory_order_relaxed);
  }
}

void Client::run(const std::atomic<bool>& stop) {
  const IdleStrategy idle(config_.spin);
  std::int64_t next_timer = 0;
  while (!stop.load(std::memory_order_relaxed)) {
    if (!connected_) {
      session_.on_disconnected();
      drain_orders();
      io_.restart();
      io_.poll();  // lets the aborted read complete before the buffer is reused
      if (!connect()) {
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        continue;
      }
    }
    io_.restart();
    const auto handled = io_.poll();
    const auto pending = ctx_.orders.size();
    drain_orders();
    if (const auto now = now_ns(); now >= next_timer) {
      next_timer = now + 100'000'000;
      session_.on_timer(wall_ms());
    }
    if (handled == 0 && pending == 0) idle.idle();
  }
}

}  // namespace ceg::fix
