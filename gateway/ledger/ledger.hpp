#pragma once
// Books what the FIX thread received. Every item is one SERIALIZABLE transaction that also moves
// fix_sessions.in_seq, so a fill and the proof that it was processed are committed together.
#include <atomic>
#include <cstdint>
#include <functional>
#include <string>
#include <vector>

#include "gateway/core/context.hpp"
#include "gateway/ledger/database.hpp"

namespace ceg {

struct RestoredState {
  std::uint32_t last_in_seq{0};
  std::uint32_t next_out_seq{1};
  bool kill_switch{false};
  std::vector<std::pair<std::uint16_t, std::int64_t>> positions;
  std::vector<std::pair<std::uint16_t, Side>> open_orders;
};

class Ledger {
 public:
  Ledger(Context& ctx, const std::string& database_url, std::string sender, std::string target);

  // Loads the committed state and reserves the first block of outbound sequence numbers.
  RestoredState restore();
  // Applies one item, retrying serialization failures and lost connections until it commits.
  void apply(const LedgerItem& item);
  void run(const std::atomic<bool>& stop, bool spin);

 private:
  void transaction(const std::function<void()>& body);
  void advance_in_seq(std::uint32_t seq);
  void book_execution(const LedgerItem& item, bool& duplicate);

  Context& ctx_;
  Database db_;
  std::string sender_, target_;
};

// 1012500 -> "101.2500"
std::string format_price(std::int64_t scaled);

}  // namespace ceg
