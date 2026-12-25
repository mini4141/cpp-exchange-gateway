"""Exchange simulator: market data over TLS WebSocket, reference data over HTTPS, orders over FIX."""

from __future__ import annotations

import asyncio
import json
import os
import secrets
import ssl
import tempfile

from aiohttp import WSMsgType, web

from .fix import FixAcceptor
from .log import log
from .market import Market


class Venue:
    def __init__(self) -> None:
        self.fix = FixAcceptor()
        self.market = Market(
            session=secrets.token_hex(3),
            order_ttl=float(os.environ.get("ORDER_TTL_SECONDS", "2")),
            on_report=self.fix.on_report,
        )
        self.fix.market = self.market
        self.subscribers: set[web.WebSocketResponse] = set()
        self.skip_md = 0

    async def market_data(self, request: web.Request) -> web.WebSocketResponse:
        ws = web.WebSocketResponse(heartbeat=5)
        await ws.prepare(request)
        await self._snapshot(ws)
        self.subscribers.add(ws)
        try:
            async for message in ws:
                if message.type is WSMsgType.TEXT and json.loads(message.data).get("type") == "resync":
                    log("md_resync")
                    await self._snapshot(ws)
        finally:
            self.subscribers.discard(ws)
        return ws

    async def _snapshot(self, ws: web.WebSocketResponse) -> None:
        for instrument in self.market.instruments:
            await ws.send_json(self.market.book_message(instrument))

    async def health(self, _: web.Request) -> web.Response:
        return web.json_response({"status": "ok"})

    async def reference(self, _: web.Request) -> web.Response:
        instruments = [
            {"id": i.id, "symbol": i.symbol, "tick_size": i.tick_size} for i in self.market.instruments
        ]
        return web.json_response({"session": self.market.session, "instruments": instruments})

    async def trades(self, _: web.Request) -> web.Response:
        return web.json_response(
            {
                "session": self.market.session,
                "open_orders": len(self.market.orders),
                "trades": self.market.trades,
            }
        )

    async def fault(self, request: web.Request) -> web.Response:
        """Faults for the demo: lose market data, cut its connection, or lose execution reports."""
        kind = request.match_info["kind"]
        if kind == "md-skip":
            self.skip_md = 5
        elif kind == "md-disconnect":
            for ws in list(self.subscribers):
                await ws.close(code=1012, message=b"venue restart")
        elif kind == "fix-drop":
            self.fix.drop_next = 3
        else:
            raise web.HTTPNotFound
        log("fault_injected", kind=kind)
        return web.json_response({"injected": kind})

    async def run_market(self, interval: float) -> None:
        while True:
            message = json.dumps(self.market.tick(), separators=(",", ":"))
            if self.skip_md > 0:
                self.skip_md -= 1
            else:
                for ws in list(self.subscribers):
                    try:
                        await ws.send_str(message)
                    except ConnectionError:
                        self.subscribers.discard(ws)
            self.fix.heartbeat()
            await asyncio.sleep(interval)


def tls_context() -> ssl.SSLContext:
    """Certificate from files (local) or from PEM text in the environment (Secrets Manager)."""
    context = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
    if "TLS_CERT_PEM" in os.environ:
        with tempfile.NamedTemporaryFile("w", suffix=".pem") as bundle:
            bundle.write(os.environ["TLS_CERT_PEM"] + "\n" + os.environ["TLS_KEY_PEM"])
            bundle.flush()
            context.load_cert_chain(bundle.name)
    else:
        context.load_cert_chain(os.environ["TLS_CERT_FILE"], os.environ["TLS_KEY_FILE"])
    return context


async def main() -> None:
    venue = Venue()
    app = web.Application()
    app.add_routes(
        [
            web.get("/healthz", venue.health),
            web.get("/api/reference", venue.reference),
            web.get("/api/trades", venue.trades),
            web.post("/admin/faults/{kind}", venue.fault),
            web.get("/md", venue.market_data),
        ]
    )
    runner = web.AppRunner(app, access_log=None)
    await runner.setup()
    await web.TCPSite(runner, "0.0.0.0", 8443, ssl_context=tls_context()).start()
    server = await asyncio.start_server(venue.fix.serve, "0.0.0.0", 9878)
    log("venue_started", session=venue.market.session)
    async with server:
        await venue.run_market(float(os.environ.get("TICK_INTERVAL_SECONDS", "0.01")))


if __name__ == "__main__":
    asyncio.run(main())
