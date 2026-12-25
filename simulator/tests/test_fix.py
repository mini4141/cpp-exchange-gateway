import random

from venue.fix import SOH, FixAcceptor, decode, encode
from venue.market import Market


class Wire:
    """Stands in for the socket and keeps the decoded messages."""

    def __init__(self) -> None:
        self.messages: list[dict[int, str]] = []

    def write(self, data: bytes) -> None:
        self.messages.append(decode(data))

    def is_closing(self) -> bool:
        return False


def client(kind: str, seq: int, body: str = "") -> dict[int, str]:
    return decode(encode(f"35={kind}{SOH}49=CEG{SOH}56=SIMEX{SOH}34={seq}{SOH}{body}"))


def order(seq: int, cl_ord_id: str) -> dict[int, str]:
    return client("D", seq, f"11={cl_ord_id}{SOH}55=ALFA{SOH}54=1{SOH}38=10{SOH}44=102.0000{SOH}")


def test_reports_made_while_the_client_is_away_are_replayed_in_order():
    acceptor = FixAcceptor()
    acceptor.market = market = Market("abc123", 60, acceptor.on_report, random.Random(1))
    acceptor.writer = Wire()
    acceptor.on_message(client("A", 1))
    acceptor.on_message(order(2, "abc123-2"))

    acceptor.writer, acceptor.logged_on = None, False
    while market.orders:
        market.tick()  # the order crosses the market and fills with nobody connected
    missed = len(acceptor.sent)

    acceptor.writer = wire = Wire()
    acceptor.on_message(client("A", 501))
    assert [m[35] for m in wire.messages] == ["A", "2"]  # it also noticed our unused numbers
    acceptor.on_message(client("2", 502, f"7=3{SOH}16=0{SOH}"))
    replayed = [m for m in wire.messages if m[35] == "8"]
    assert [int(m[34]) for m in replayed] == list(range(3, missed + 1))
    assert all(m[43] == "Y" for m in replayed)
    assert {m[17] for m in replayed if m[150] == "F"} == {t["exec_id"] for t in market.trades}
