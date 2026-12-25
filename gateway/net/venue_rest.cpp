#include "gateway/net/venue_rest.hpp"

#include <openssl/ssl.h>

#include <boost/asio/io_context.hpp>
#include <boost/asio/ip/tcp.hpp>
#include <boost/asio/ssl/host_name_verification.hpp>
#include <boost/beast/core.hpp>
#include <boost/beast/http.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/json.hpp>
#include <stdexcept>

namespace ceg::net {
namespace asio = boost::asio;
namespace beast = boost::beast;
namespace http = beast::http;

asio::ssl::context make_tls_context(const Config& config) {
  asio::ssl::context tls(asio::ssl::context::tls_client);
  tls.set_options(asio::ssl::context::default_workarounds | asio::ssl::context::no_tlsv1 |
                  asio::ssl::context::no_tlsv1_1);
  tls.set_verify_mode(asio::ssl::verify_peer);
  tls.set_verify_callback(asio::ssl::host_name_verification(config.venue_host));
  if (!config.tls_ca_pem.empty()) {
    tls.add_certificate_authority(asio::buffer(config.tls_ca_pem));
  } else if (!config.tls_ca_file.empty()) {
    tls.load_verify_file(config.tls_ca_file);
  } else {
    throw std::runtime_error("TLS_CA_FILE or TLS_CA_PEM is required");
  }
  return tls;
}

ReferenceData fetch_reference_data(const Config& config) {
  asio::io_context io;
  auto tls = make_tls_context(config);
  beast::ssl_stream<beast::tcp_stream> stream(io, tls);
  asio::ip::tcp::resolver resolver(io);
  beast::get_lowest_layer(stream).connect(resolver.resolve(config.venue_host, config.venue_port));
  if (SSL_set_tlsext_host_name(stream.native_handle(), config.venue_host.c_str()) != 1) {
    throw std::runtime_error("cannot set the TLS server name");
  }
  stream.handshake(asio::ssl::stream_base::client);

  http::request<http::empty_body> request{http::verb::get, "/api/reference", 11};
  request.set(http::field::host, config.venue_host);
  request.set(http::field::connection, "close");
  http::write(stream, request);
  beast::flat_buffer buffer;
  http::response<http::string_body> response;
  http::read(stream, buffer, response);
  if (response.result() != http::status::ok) throw std::runtime_error("reference data request failed");

  ReferenceData out;
  const auto body = boost::json::parse(response.body());
  out.venue_session = std::string(body.at("session").as_string());
  for (const auto& item : body.at("instruments").as_array()) {
    Instrument instrument;
    instrument.id = item.at("id").to_number<std::uint16_t>();
    if (instrument.id >= kMaxInstruments) throw std::runtime_error("instrument id out of range");
    instrument.symbol.assign(std::string_view(item.at("symbol").as_string()));
    instrument.tick_size = item.at("tick_size").to_number<std::int64_t>();
    if (instrument.tick_size <= 0) throw std::runtime_error("tick size must be positive");
    out.instruments.push_back(instrument);
  }
  return out;
}

}  // namespace ceg::net
