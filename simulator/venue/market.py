"""Synthetic market and matching rules. Prices are integers in units of 0.0001."""

from __future__ import annotations

import random
import time
from collections.abc import Callable
from dataclasses import dataclass, field

PASSIVE_FILL_CHANCE = 0.06
PARTIAL_FILL_CHANCE = 0.4


@dataclass
class Instrument:
    id: int
    symbol: str
    tick_size: int
    mid: int
    start: int = 0

    def __post_init__(self) -> None:
        self.start = self.mid

    @property
    def bid(self) -> int:
        return self.mid - self.tick_size

    @property
    def ask(self) -> int:
        return self.mid + self.tick_size


@dataclass
class Order:
    cl_ord_id: str
    instrument: Instrument
    side: str  # FIX: "1" buy, "2" sell
    qty: int
    price: int
    expires_at: float
    filled: int = 0

    @property
    def leaves(self) -> int:
        return self.qty - self.filled


@dataclass
class Report:
    """What an execution report says; the FIX layer turns it into a message."""

    order: Order
    exec_id: str
    exec_type: str
    ord_status: str
    last_qty: int = 0
    last_price: int = 0


@dataclass
class Market:
    session: str
    order_ttl: float
    on_report: Callable[[Report], None]
    rng: random.Random = field(default_factory=random.Random)
    orders: dict[str, Order] = field(default_factory=dict)
    trades: list[dict] = field(default_factory=list)
    seen_ids: set[str] = field(default_factory=set)
    exec_count: int = 0
    md_seq: int = 0
    instruments: list[Instrument] = field(
        default_factory=lambda: [
            Instrument(0, "ALFA", 100, 1_012_500),
            Instrument(1, "BRVO", 100, 456_700),
            Instrument(2, "CHRL", 200, 2_310_000),
            Instrument(3, "DLTA", 500, 5_250_000),
            Instrument(4, "ECHO", 100, 187_500),
        ]
    )

    def tick(self) -> dict:
        """Moves one instrument, matches its resting orders and returns the market data message."""
        instrument = self.rng.choice(self.instruments)
        # Random walk with a pull back to the start price, so positions keep turning over.
        drift = (instrument.start - instrument.mid) / (instrument.tick_size * 400)
        move = self.rng.random() + drift
        instrument.mid += instrument.tick_size * ((move > 0.8) - (move < 0.2))
        self._match(instrument)
        self._expire()
        self.md_seq += 1
        return self.book_message(instrument)

    def book_message(self, instrument: Instrument) -> dict:
        return {
            "type": "tick",
            "seq": self.md_seq,
            "i": instrument.id,
            "b": instrument.bid,
            "a": instrument.ask,
            "bq": self.rng.randint(1, 20) * 10,
            "aq": self.rng.randint(1, 20) * 10,
        }

    def new_order(self, cl_ord_id: str, symbol: str, side: str, qty: int, price: int) -> None:
        if cl_ord_id in self.seen_ids:
            return
        instrument = next(i for i in self.instruments if i.symbol == symbol)
        order = Order(cl_ord_id, instrument, side, qty, price, time.monotonic() + self.order_ttl)
        self.seen_ids.add(cl_ord_id)
        self.orders[cl_ord_id] = order
        self._report(order, "0", "0")

    def _match(self, instrument: Instrument) -> None:
        for order in [o for o in self.orders.values() if o.instrument is instrument]:
            buy = order.side == "1"
            crosses = order.price >= instrument.ask if buy else order.price <= instrument.bid
            at_touch = order.price >= instrument.bid if buy else order.price <= instrument.ask
            if crosses or (at_touch and self.rng.random() < PASSIVE_FILL_CHANCE):
                partial = order.leaves > 1 and self.rng.random() < PARTIAL_FILL_CHANCE
                self._fill(order, self.rng.randint(1, order.leaves - 1) if partial else order.leaves)

    def _fill(self, order: Order, qty: int) -> None:
        order.filled += qty
        report = self._report(order, "F", "2" if order.leaves == 0 else "1", qty, order.price)
        self.trades.append(
            {
                "exec_id": report.exec_id,
                "cl_ord_id": order.cl_ord_id,
                "symbol": order.instrument.symbol,
                "side": "buy" if order.side == "1" else "sell",
                "qty": qty,
                "price": order.price,
                "at_ms": int(time.time() * 1000),
            }
        )
        if order.leaves == 0:
            del self.orders[order.cl_ord_id]

    def _expire(self) -> None:
        now = time.monotonic()
        for order in [o for o in self.orders.values() if o.expires_at <= now]:
            del self.orders[order.cl_ord_id]
            self._report(order, "C", "C")

    def _report(self, order: Order, exec_type: str, status: str, qty: int = 0, price: int = 0) -> Report:
        self.exec_count += 1
        report = Report(order, f"{self.session}-e{self.exec_count}", exec_type, status, qty, price)
        self.on_report(report)
        return report
