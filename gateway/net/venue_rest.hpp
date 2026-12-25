#pragma once
#include <boost/asio/ssl/context.hpp>
#include <string>
#include <vector>

#include "gateway/core/config.hpp"
#include "gateway/core/types.hpp"

namespace ceg::net {

// TLS 1.2+ client context that trusts only the configured CA.
boost::asio::ssl::context make_tls_context(const Config& config);

struct ReferenceData {
  std::string venue_session;
  std::vector<Instrument> instruments;
};

// GET /api/reference over HTTPS.
ReferenceData fetch_reference_data(const Config& config);

}  // namespace ceg::net
