"""FIX 4.4 acceptor: logon, heartbeat, resend request, gap fill, new order, execution report."""

from __future__ import annotations

import asyncio
import time
from datetime import UTC, datetime

from .log import log
from .market import Market, Report

SOH = "\x01"
ADMIN = None  # stored instead of a body for messages that are gap-filled, never replayed


def encode(body: str) -> bytes:
    head = f"8=FIX.4.4{SOH}9={len(body)}{SOH}{body}".encode("ascii")
    return head + f"10={sum(head) % 256:03d}{SOH}".encode("ascii")


def decode(frame: bytes) -> dict[int, str]:
    pairs = (item.split("=", 1) for item in frame.decode("ascii").split(SOH) if item)
    return {int(tag): value for tag, value in pairs}


def timestamp() -> str:
    return datetime.now(UTC).strftime("%Y%m%d-%H:%M:%S.%f")[:-3]


def price_text(price: int) -> str:
    return f"{price // 10_000}.{price % 10_000:04d}"


def parse_price(text: str) -> int:
    whole, _, fraction = text.partition(".")
    return int(whole) * 10_000 + int(fraction.ljust(4, "0")[:4])


async def read_frame(reader: asyncio.StreamReader) -> bytes:
    begin = await reader.readuntil(SOH.encode())
    length = await reader.readuntil(SOH.encode())
    if begin != b"8=FIX.4.4\x01" or not length.startswith(b"9="):
        raise ValueError("not a FIX 4.4 stream")
    rest = await reader.readexactly(int(length[2:-1]) + 7)
    frame = begin + length + rest
    if int(rest[-4:-1]) != sum(frame[:-7]) % 256:
        raise ValueError("bad checksum")
    return frame


class FixAcceptor:
    """Sequence state outlives connections, so execution reports produced while the client is away
    are numbered, stored and delivered when it asks for them."""

    def __init__(self, sender: str = "SIMEX", target: str = "CEG") -> None:
        self.sender, self.target = sender, target
        self.market: Market | None = None
        self.sent: list[tuple[str, str | None]] = []  # index + 1 is the sequence number
        self.expected_in = 1
        self.resend_pending = False
        self.writer: asyncio.StreamWriter | None = None
        self.logged_on = False
        self.drop_next = 0
        self.last_sent = 0.0

    # Outbound -----------------------------------------------------------------

    def _write(self, msg_type: str, seq: int, body: str, dup: bool = False) -> None:
        if self.writer is None or self.writer.is_closing():
            return
        flag = f"43=Y{SOH}" if dup else ""
        head = f"35={msg_type}{SOH}49={self.sender}{SOH}56={self.target}{SOH}34={seq}{SOH}"
        self.writer.write(encode(f"{head}{flag}52={timestamp()}{SOH}{body}"))
        self.last_sent = time.monotonic()

    def _send(self, msg_type: str, body: str, app: bool = False) -> None:
        self.sent.append((msg_type, body if app else ADMIN))
        if app and (not self.logged_on or self.drop_next > 0):
            self.drop_next = max(0, self.drop_next - 1)
            return
        self._write(msg_type, len(self.sent), body)

    def on_report(self, report: Report) -> None:
        o = report.order
        fields = [
            (11, o.cl_ord_id), (17, report.exec_id), (150, report.exec_type), (39, report.ord_status),
            (55, o.instrument.symbol), (54, o.side), (38, o.qty), (44, price_text(o.price)),
            (32, report.last_qty), (31, price_text(report.last_price)), (14, o.filled), (151, o.leaves),
            (60, timestamp()),
        ]  # fmt: skip
        self._send("8", "".join(f"{tag}={value}{SOH}" for tag, value in fields), app=True)

    def heartbeat(self) -> None:
        if self.logged_on and time.monotonic() - self.last_sent > 5:
            self._send("0", "")

    # Inbound ------------------------------------------------------------------

    def on_message(self, m: dict[int, str]) -> None:
        kind, seq = m[35], int(m[34])
        if kind == "2":
            self._replay(int(m[7]))
        if kind == "A":
            self.logged_on = True
            self.resend_pending = False
            self._send("A", f"98=0{SOH}108={m.get(108, '5')}{SOH}")
            log("fix_logon", client_seq=seq, expected=self.expected_in, our_seq=len(self.sent))
        if seq > self.expected_in:
            if not self.resend_pending:
                self.resend_pending = True
                self._send("2", f"7={self.expected_in}{SOH}16=0{SOH}")
                log("fix_gap_detected", expected=self.expected_in, received=seq)
            return
        if seq < self.expected_in:
            return
        if kind == "4":
            log("fix_gap_filled", start=seq, next=int(m[36]))
            self.expected_in = max(self.expected_in, int(m[36]))
            self.resend_pending = False
            return
        self.expected_in += 1
        if kind == "1":
            self._send("0", f"112={m[112]}{SOH}")
        elif kind == "D":
            assert self.market is not None
            self.market.new_order(m[11], m[55], m[54], int(m[38]), parse_price(m[44]))

    def _replay(self, begin: int) -> None:
        """Resends stored application messages; runs of session messages become one gap fill."""
        gap_start: int | None = None
        replayed = 0
        last = len(self.sent)
        for seq in range(begin, last + 1):
            msg_type, body = self.sent[seq - 1]
            if body is ADMIN:
                gap_start = gap_start or seq
                continue
            if gap_start:
                self._write("4", gap_start, f"123=Y{SOH}36={seq}{SOH}", dup=True)
                gap_start = None
            self._write(msg_type, seq, body, dup=True)
            replayed += 1
        if gap_start:
            self._write("4", gap_start, f"123=Y{SOH}36={last + 1}{SOH}", dup=True)
        log("fix_replayed", start=begin, end=last, messages=replayed)

    async def serve(self, reader: asyncio.StreamReader, writer: asyncio.StreamWriter) -> None:
        if self.writer is not None:
            self.writer.close()  # a new connection replaces a dead one
        self.writer, self.logged_on = writer, False
        try:
            while True:
                self.on_message(decode(await read_frame(reader)))
        except (asyncio.IncompleteReadError, ConnectionError, ValueError) as error:
            log("fix_disconnected", reason=type(error).__name__)
        finally:
            writer.close()
            if self.writer is writer:
                self.writer, self.logged_on = None, False
