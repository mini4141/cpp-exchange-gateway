#include "gateway/core/config.hpp"

#include <sstream>

namespace ceg {
namespace {

std::string env(const char* name, const std::string& fallback) {
  const char* value = std::getenv(name);  // NOLINT(concurrency-mt-unsafe): read before threads start
  return value != nullptr ? value : fallback;
}

}  // namespace

Config Config::from_env() {
  Config c;
  c.venue_host = env("VENUE_HOST", "localhost");
  c.venue_port = env("VENUE_PORT", "8443");
  c.fix_port = env("FIX_PORT", "9878");
  c.tls_ca_file = env("TLS_CA_FILE", "");
  c.tls_ca_pem = env("TLS_CA_PEM", "");
  c.database_url = env("DATABASE_URL", "");
  if (c.database_url.empty()) throw std::runtime_error("DATABASE_URL is required");
  c.admin_port = static_cast<std::uint16_t>(std::stoi(env("ADMIN_PORT", "9100")));
  c.max_position = std::stoll(env("MAX_POSITION", "100"));
  c.order_qty = std::stoi(env("ORDER_QTY", "10"));
  c.spin = env("IDLE_STRATEGY", "sleep") == "spin";
  std::stringstream cpus(env("PIN_CPUS", ""));
  for (std::string item; std::getline(cpus, item, ',');) {
    c.pin_cpus.push_back(static_cast<unsigned>(std::stoul(item)));
  }
  return c;
}

}  // namespace ceg
