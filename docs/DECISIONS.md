# Decisions

| Date | Decision | Reason |
|---|---|---|
| 2026-12-25 | The C++ toolchain, Node, Python tools and Playwright run in containers; nothing installed on the host. MSVC is covered by the CI job. | The PC stays unchanged and every machine gets the same versions. |
| 2026-12-25 | GCC 13 and clang-tidy 18 on Ubuntu 24.04; vcpkg pinned to release 2026.10.16. | Current LTS toolchain with coroutines and `std::format`. |
| 2026-12-25 | Outbound FIX numbers are reserved in PostgreSQL in blocks of 500, as a high-water mark. | No database write on the hot path, and a restart can never reuse a number. The venue asks for the unused rest and gets a gap fill. |
| 2026-12-25 | The inbound sequence number is committed in the same transaction as the fill. | Recovery starts exactly at the first message whose effect is missing. |
| 2026-12-25 | A resend request is answered with SequenceReset-GapFill, never with the old orders. | An order priced before an outage must not reach the market after it. |
| 2026-12-25 | Orders are allowed only after a TestRequest round trip. | It proves that both directions have caught up. |
| 2026-12-25 | The process is crash-only: SIGTERM exits at once. | One start path, which is always the recovery path. |
| 2026-12-25 | The kill switch is stored in PostgreSQL. | A restart must not turn trading back on. |
| 2026-12-25 | The FIX link is plain TCP inside the private network; market data and REST use TLS. | Venues usually run FIX over a private line; TLS is shown on the WebSocket and HTTPS side. |
| 2026-12-25 | The BFF serves the built Angular console, so both are one container. | One service less to run; the source stays in `bff/` and `console/`. |
| 2026-12-25 | Resting orders expire at the venue after two seconds. | The FIX subset has no cancel message, and quotes must not go stale. |
| 2026-12-25 | The load balancer admits only the deployer's address, over HTTP. | The console has a kill switch and no user accounts; a certificate would need a domain. |
| 2026-12-25 | Prometheus and Grafana share one Fargate task. | They talk over localhost, which saves a task and a DNS name. |
| 2026-12-25 | The gateway's event buffer drops fills before session events. | Found in the cloud drill: a console that reconnected late saw only fills and missed the recovery. |
