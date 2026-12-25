#include "gateway/net/admin_server.hpp"

#include <boost/asio/co_spawn.hpp>
#include <boost/asio/detached.hpp>
#include <boost/asio/steady_timer.hpp>
#include <boost/asio/use_awaitable.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/websocket.hpp>
#include <algorithm>
#include <boost/json.hpp>
#include <chrono>
#include <format>
#include <iostream>
#include <optional>

namespace ceg::net {
namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;
namespace websocket = beast::websocket;
namespace json = boost::json;
using asio::use_awaitable;
using tcp = asio::ip::tcp;

namespace {
constexpr std::size_t kRecentEvents = 200;
constexpr std::size_t kWindowSeconds = 10;
constexpr double kNsPerUs = 1'000.0;
constexpr double kNsPerSecond = 1e9;
}  // namespace

void AdminServer::run() {
  asio::co_spawn(io_, accept_loop(), [](const std::exception_ptr& error) {
    if (error) std::rethrow_exception(error);  // a gateway nobody can observe must not keep trading
  });
  asio::co_spawn(io_, pump(), asio::detached);
  io_.run();
}

asio::awaitable<void> AdminServer::accept_loop() {
  tcp::acceptor acceptor(io_, {tcp::v4(), config_.admin_port});
  for (;;) {
    auto socket = co_await acceptor.async_accept(use_awaitable);
    asio::co_spawn(io_, serve(std::move(socket)), asio::detached);
  }
}

void AdminServer::drain(EventQueue& queue) {
  Event event;
  while (queue.try_pop(event)) {
    auto line = std::format(R"({{"type":"event","level":"info","ts":{},"event":"{}",{}}})", event.at_ms,
                            event.type.data(), event.fields.data());
    record(std::move(line), std::string_view(event.type.data()) == "fill_booked");
  }
}

void AdminServer::record(std::string line, bool fill) {
  std::cout << line << '\n';
  recent_.push_back({next_event_++, fill, std::move(line)});
  if (recent_.size() <= kRecentEvents) return;
  // Fills are frequent and stored in the ledger anyway, so they leave first. Otherwise they would
  // push out the few events that explain a recovery.
  const auto oldest_fill = std::ranges::find_if(recent_, &Line::fill);
  recent_.erase(oldest_fill == recent_.end() ? recent_.begin() : oldest_fill);
}

asio::awaitable<void> AdminServer::pump() {
  asio::steady_timer timer(io_);
  auto next_second = std::chrono::steady_clock::now();
  for (;;) {
    drain(ctx_.md_events);
    drain(ctx_.fix_events);
    drain(ctx_.ledger_events);
    std::cout.flush();
    if (std::chrono::steady_clock::now() >= next_second) {
      next_second += std::chrono::seconds(1);
      history_.push_back(ctx_.tick_to_order.snapshot());
      if (history_.size() > kWindowSeconds + 1) history_.pop_front();
      for (std::size_t i = 0; i < window_.size(); ++i) window_[i] = history_.back()[i] - history_.front()[i];
    }
    timer.expires_after(std::chrono::milliseconds(20));
    co_await timer.async_wait(use_awaitable);
  }
}

std::string AdminServer::health() const {
  return json::serialize(json::object{{"status", "ok"},
                                      {"fix", to_string(ctx_.fix_state.load())},
                                      {"market_data", ctx_.md_connected.load() ? "connected" : "down"},
                                      {"venue_session", ctx_.venue_session}});
}

std::string AdminServer::snapshot() const {
  json::array books;
  for (const auto& instrument : ctx_.instruments) {
    const auto& book = ctx_.books[instrument.id];
    books.push_back(json::object{{"symbol", instrument.symbol.view()},
                                 {"bid", book.bid.load(std::memory_order_relaxed)},
                                 {"ask", book.ask.load(std::memory_order_relaxed)},
                                 {"bidQty", book.bid_qty.load(std::memory_order_relaxed)},
                                 {"askQty", book.ask_qty.load(std::memory_order_relaxed)},
                                 {"position", ctx_.positions[instrument.id].load(std::memory_order_relaxed)}});
  }
  return json::serialize(json::object{
      {"type", "snapshot"},
      {"ts", wall_ms()},
      {"venueSession", ctx_.venue_session},
      {"fix", json::object{{"state", to_string(ctx_.fix_state.load())},
                           {"inSeq", ctx_.in_seq.load()},
                           {"outSeq", ctx_.out_seq.load()},
                           {"gaps", ctx_.counters.fix_gaps.load()},
                           {"replayed", ctx_.counters.fix_replayed.load()}}},
      {"marketData", json::object{{"connected", ctx_.md_connected.load()},
                                  {"gaps", ctx_.counters.md_gaps.load()},
                                  {"connects", ctx_.counters.md_connects.load()}}},
      {"killSwitch", ctx_.kill_switch.load()},
      {"latency", json::object{{"p50Us", LatencyHistogram::quantile(window_, 0.50) / kNsPerUs},
                               {"p99Us", LatencyHistogram::quantile(window_, 0.99) / kNsPerUs},
                               {"samples", LatencyHistogram::total(window_)}}},
      {"books", std::move(books)}});
}

std::string AdminServer::metrics() const {
  std::string out;
  const auto counter = [&](std::string_view name, std::string_view help, std::uint64_t value) {
    out += std::format("# HELP {0} {1}\n# TYPE {0} counter\n{0} {2}\n", name, help, value);
  };
  const auto gauge = [&](std::string_view name, std::string_view help, std::int64_t value) {
    out += std::format("# HELP {0} {1}\n# TYPE {0} gauge\n{0} {2}\n", name, help, value);
  };
  const auto& c = ctx_.counters;
  counter("gateway_ticks_total", "Market data ticks received", c.ticks);
  counter("gateway_md_gaps_total", "Market data gaps detected", c.md_gaps);
  counter("gateway_md_connects_total", "Market data connections opened", c.md_connects);
  counter("gateway_orders_sent_total", "Orders written to the FIX session", c.orders_sent);
  counter("gateway_orders_dropped_total", "Orders dropped while the session was not active", c.orders_dropped);
  counter("gateway_fix_gaps_total", "Inbound FIX gaps detected", c.fix_gaps);
  counter("gateway_fix_replayed_total", "Inbound FIX messages received as replays", c.fix_replayed);
  counter("gateway_fills_booked_total", "Fills booked in the ledger", c.fills_booked);
  counter("gateway_fills_duplicate_total", "Fills ignored because the execution id was booked", c.fills_duplicate);
  counter("gateway_serialization_retries_total", "Transactions retried after a serialization failure",
          c.serialization_retries);
  counter("gateway_events_lost_total", "Console events dropped because the queue was full", c.events_lost);
  gauge("gateway_fix_state", "0 disconnected, 1 logon sent, 2 recovering, 3 active",
        static_cast<std::int64_t>(ctx_.fix_state.load()));
  gauge("gateway_kill_switch", "1 when new orders are stopped", ctx_.kill_switch ? 1 : 0);
  gauge("gateway_ledger_queue_depth", "Items waiting for the ledger thread",
        static_cast<std::int64_t>(ctx_.ledger.size()));
  out += "# HELP gateway_position Position per instrument\n# TYPE gateway_position gauge\n";
  for (const auto& i : ctx_.instruments) {
    out += std::format("gateway_position{{symbol=\"{}\"}} {}\n", i.symbol.view(), ctx_.positions[i.id].load());
  }

  constexpr std::string_view kName = "gateway_tick_to_order_seconds";
  out += std::format("# HELP {0} Tick receipt to order written\n# TYPE {0} histogram\n", kName);
  const auto counts = ctx_.tick_to_order.snapshot();
  constexpr auto kBounds = LatencyHistogram::bounds();
  std::uint64_t cumulative = 0;
  for (std::size_t i = 0; i < kBounds.size(); ++i) {
    cumulative += counts[i];
    out += std::format("{}_bucket{{le=\"{:.9g}\"}} {}\n", kName, kBounds[i] / kNsPerSecond, cumulative);
  }
  cumulative += counts.back();
  out += std::format("{0}_bucket{{le=\"+Inf\"}} {1}\n{0}_sum {2:.9f}\n{0}_count {1}\n", kName, cumulative,
                     static_cast<double>(ctx_.tick_to_order.sum_ns()) / kNsPerSecond);
  return out;
}

asio::awaitable<void> AdminServer::serve(tcp::socket socket) {
  try {
    beast::tcp_stream stream(std::move(socket));
    beast::flat_buffer buffer;
    stream.expires_after(std::chrono::seconds(10));
    http::request<http::string_body> request;
    co_await http::async_read(stream, buffer, request, use_awaitable);

    if (websocket::is_upgrade(request) && request.target() == "/events") {
      websocket::stream<beast::tcp_stream> ws(std::move(stream));
      beast::get_lowest_layer(ws).expires_never();
      ws.set_option(websocket::stream_base::timeout::suggested(beast::role_type::server));
      co_await ws.async_accept(request, use_awaitable);
      asio::steady_timer timer(io_);
      std::uint64_t cursor = 0;
      for (;;) {
        // Searched again after every write: the buffer changes while the coroutine is suspended.
        for (;;) {
          const auto next = std::ranges::lower_bound(recent_, cursor, {}, &Line::number);
          if (next == recent_.end()) break;
          cursor = next->number + 1;
          const auto line = next->json;
          co_await ws.async_write(asio::buffer(line), use_awaitable);
        }
        const auto state = snapshot();
        co_await ws.async_write(asio::buffer(state), use_awaitable);
        timer.expires_after(std::chrono::milliseconds(200));
        co_await timer.async_wait(use_awaitable);
      }
    }

    http::response<http::string_body> response{http::status::ok, request.version()};
    response.set(http::field::content_type, "application/json");
    if (request.target() == "/healthz") {
      response.body() = health();
    } else if (request.target() == "/metrics") {
      response.set(http::field::content_type, "text/plain; version=0.0.4");
      response.body() = metrics();
    } else if (request.target() == "/kill-switch" && request.method() == http::verb::post) {
      boost::system::error_code error;
      const auto body = json::parse(request.body(), error);
      const auto* on = !error && body.is_object() ? body.as_object().if_contains("on") : nullptr;
      if (on != nullptr && on->is_bool()) {
        ctx_.kill_switch = on->as_bool();
        const auto line = std::format(R"({{"type":"event","level":"warn","ts":{},"event":"kill_switch","on":{}}})",
                                      wall_ms(), on->as_bool());
        record(line, false);
        response.body() = std::format(R"({{"on":{}}})", on->as_bool());
      } else {
        response.result(http::status::bad_request);
        response.body() = R"({"error":"body must be {\"on\": true|false}"})";
      }
    } else {
      response.result(http::status::not_found);
      response.body() = R"({"error":"not found"})";
    }
    response.prepare_payload();
    co_await http::async_write(stream, response, use_awaitable);
  } catch (const std::exception&) {
    // The peer went away; its coroutine ends and the gateway carries on.
    co_return;
  }
}

}  // namespace ceg::net
