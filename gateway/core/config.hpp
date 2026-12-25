#pragma once
#include <cstdint>
#include <cstdlib>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

namespace ceg {

struct Config {
  std::string venue_host, venue_port, fix_port;
  std::string tls_ca_file, tls_ca_pem;
  std::string database_url;
  std::string sender{"CEG"}, target{"SIMEX"};
  std::uint16_t admin_port{9100};
  std::int64_t max_position{100};
  std::int32_t order_qty{10};
  bool spin{false};
  std::vector<unsigned> pin_cpus;  // market data, strategy, FIX, ledger

  [[nodiscard]] std::optional<unsigned> cpu(std::size_t index) const {
    return index < pin_cpus.size() ? std::optional(pin_cpus[index]) : std::nullopt;
  }

  static Config from_env();
};

}  // namespace ceg
