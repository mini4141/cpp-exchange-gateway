#pragma once
#include <cstdint>
#include <string_view>

namespace ceg {

enum class OrderState : std::uint8_t {
  PendingNew, New, PartiallyFilled, Filled, Canceled, Expired, Rejected, NotReceived
};

inline std::string_view to_string(OrderState state) noexcept {
  switch (state) {
    case OrderState::New: return "new";
    case OrderState::PartiallyFilled: return "partially_filled";
    case OrderState::Filled: return "filled";
    case OrderState::Canceled: return "canceled";
    case OrderState::Expired: return "expired";
    case OrderState::Rejected: return "rejected";
    case OrderState::NotReceived: return "not_received";
    default: return "pending_new";
  }
}

inline OrderState order_state_from(std::string_view text) noexcept {
  for (auto s : {OrderState::New, OrderState::PartiallyFilled, OrderState::Filled, OrderState::Canceled,
                 OrderState::Expired, OrderState::Rejected, OrderState::NotReceived}) {
    if (to_string(s) == text) return s;
  }
  return OrderState::PendingNew;
}

inline bool is_final(OrderState s) noexcept {
  return s == OrderState::Filled || s == OrderState::Canceled || s == OrderState::Expired ||
         s == OrderState::Rejected;
}

// Applies the OrdStatus (tag 39) of an execution report. A final state never changes again, so a
// replayed report cannot reopen an order.
inline OrderState next_state(OrderState current, char ord_status) noexcept {
  if (is_final(current)) return current;
  switch (ord_status) {
    case '0': return current == OrderState::PartiallyFilled ? current : OrderState::New;
    case '1': return OrderState::PartiallyFilled;
    case '2': return OrderState::Filled;
    case '4': return OrderState::Canceled;
    case '8': return OrderState::Rejected;
    case 'C': return OrderState::Expired;
    default: return current;
  }
}

}  // namespace ceg
