#pragma once
// Rule strategy: rest one buy below and one sell above the mid price, skewed against the current
// position, and never let position plus open quantity pass the limit. No I/O and no allocation.
#include <array>
#include <atomic>
#include <cstdint>

#include "gateway/core/types.hpp"

namespace ceg {

class Strategy {
 public:
  Strategy(std::int64_t max_position, std::int32_t order_qty, const std::atomic<bool>& kill_switch)
      : max_position_(max_position), order_qty_(order_qty), kill_switch_(kill_switch) {}

  void set_instrument(const Instrument& instrument) { tick_size_[instrument.id] = instrument.tick_size; }
  void restore_position(std::uint16_t instrument, std::int64_t qty) { position_[instrument] = qty; }
  void restore_open_order(std::uint16_t instrument, Side side) { slot(instrument, side) = Slot::Working; }

  // Calls emit(OrderRequest) for every order the tick triggers; emit returns false if not accepted.
  template <typename Emit>
  void on_tick(const Tick& tick, Emit&& emit) {
    if (kill_switch_.load(std::memory_order_relaxed)) return;
    const auto step = tick_size_[tick.instrument];
    const auto position = position_[tick.instrument];
    const auto fair = (tick.bid + tick.ask) / 2 - step * (position / order_qty_);
    if (position + order_qty_ <= max_position_) {
      quote(tick, Side::Buy, (fair - step) / step * step, emit);
    }
    if (position - order_qty_ >= -max_position_) {
      quote(tick, Side::Sell, (fair + 2 * step - 1) / step * step, emit);
    }
  }

  void on_input(const StrategyInput& input) {
    const auto& e = input.execution;
    switch (input.kind) {
      case StrategyInput::Kind::OrderDropped:
        slot(e.instrument, e.side) = Slot::Free;
        break;
      case StrategyInput::Kind::SessionSynced:
        // The venue has answered everything we sent, so an unacknowledged order never arrived.
        for (auto& sides : slots_) {
          for (auto& s : sides) {
            if (s == Slot::Pending) s = Slot::Free;
          }
        }
        break;
      case StrategyInput::Kind::Execution:
        if (e.is_fill()) position_[e.instrument] += e.side == Side::Buy ? e.last_qty : -e.last_qty;
        slot(e.instrument, e.side) = e.is_terminal() ? Slot::Free : Slot::Working;
        break;
    }
  }

  [[nodiscard]] std::int64_t position(std::uint16_t instrument) const { return position_[instrument]; }

 private:
  enum class Slot : std::uint8_t { Free, Pending, Working };

  Slot& slot(std::uint16_t instrument, Side side) {
    return slots_[instrument][static_cast<std::size_t>(side)];
  }

  template <typename Emit>
  void quote(const Tick& tick, Side side, std::int64_t price, Emit& emit) {
    auto& s = slot(tick.instrument, side);
    if (s != Slot::Free) return;
    if (emit(OrderRequest{tick.instrument, side, order_qty_, price, tick.received_ns})) s = Slot::Pending;
  }

  std::int64_t max_position_;
  std::int32_t order_qty_;
  const std::atomic<bool>& kill_switch_;
  std::array<std::int64_t, kMaxInstruments> tick_size_{};
  std::array<std::int64_t, kMaxInstruments> position_{};
  std::array<std::array<Slot, 2>, kMaxInstruments> slots_{};
};

}  // namespace ceg
