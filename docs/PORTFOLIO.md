# C++ Exchange Gateway

**A C++20 trading gateway that reads market data over a TLS WebSocket, trades over FIX 4.4 and books every fill into PostgreSQL in serializable transactions. Kill it with orders open, start it again, and the ledger equals the exchange's trade list.**

Repository: https://github.com/mini4141/cpp-exchange-gateway

## The problem

A connection to an exchange has two jobs that pull in opposite directions. It must react in microseconds, and it must never lose or double-book a fill. Database writes on the fast path make it slow; skipping them makes a crash expensive, because the exchange keeps trading while the gateway is gone.

The one provable behaviour: **the gateway is killed with orders open, restarted, recovers the FIX session by sequence number, and the comparison with the exchange shows zero differences.** Everything talks to a simulator written for this project. There is no real exchange or money.

## Architecture

```mermaid
flowchart LR
  subgraph GW[C++ gateway]
    MD[market data thread] -->|lock-free queue| ST[strategy thread]
    ST -->|lock-free queue| FX[FIX thread]
    FX -->|executions| ST
    FX -->|lock-free queue| LG[ledger thread]
    AD[admin thread]
  end
  SIM[Exchange simulator] -->|TLS WebSocket| MD
  FX <-->|FIX 4.4| SIM
  LG -->|serializable tx| PG[(PostgreSQL)]
  AD -->|events| BFF[Node backend]
  BFF -->|compare trades and fills| PG
  BFF -->|WebSocket| UI[Angular console]
  AD --> PR[Prometheus] --> GF[Grafana]
```

1. The market data thread parses each tick in place and passes it on. It notices missing numbers and asks for a snapshot.
2. The strategy rests one buy and one sell around the mid price, leans against its position and respects a position limit and a kill switch.
3. The FIX thread encodes the order into a fixed buffer and writes it to the socket. No memory is allocated from tick to order, and a test counts allocations to prove it.
4. The ledger thread books each execution in one serializable transaction: order state, fill, balanced entries and the FIX sequence number together.
5. A job in the Node backend compares the exchange's trade list with the ledger every five seconds.

## How a restart loses nothing

- **Inbound.** The sequence number is committed with the fill it belongs to. After a crash the gateway knows the last message whose effect is stored, and asks the exchange to resend everything after it.
- **Twice is the same as once.** The exchange's execution id is unique in the database, so a replayed fill changes nothing.
- **Outbound.** Sequence numbers are reserved in blocks of 500 ahead of time. The fast path never waits for the database, and a restart starts above anything that may have been used. The exchange asks for the unused numbers and gets a gap fill, never an old order.
- **No trading before both sides agree.** Orders are allowed only after a TestRequest has made the round trip.
- **One way to start.** The process ends at once on SIGTERM, so a deployment, a crash and a kill all take the same tested recovery path.

## Results

| Measurement | Result |
|---|---|
| Restart drill, local | killed for 3 s, 4 missed trades, 12 FIX messages replayed, 4,186 trades equal to 4,186 fills |
| Restart drill, AWS | ECS task stopped and replaced, 59 s without a session, 7 missed trades, 13 FIX sequence numbers recovered, 7,248 trades equal to 7,248 fills |
| Tick to order, laptop | p50 74 µs, p99 3.8 ms |
| Tick to order, Fargate with half a vCPU | p50 174 µs, p99 1.4 ms |
| Encode a FIX order | 96 ns |
| Parse a tick | 173 ns |
| Queue hand-over to another thread and back | 192 ns |

The laptop runs Docker Desktop on an Intel i5-8350U; both use the same GCC 13 build with `-O3`. Latency counts from tick receipt to the order written to the socket. These are container numbers with scheduler noise in the p99, not exchange-grade latency.

## Stack and requirements

| Requirement in the target role | Where it is shown |
|---|---|
| Modern C++ with multithreading and async I/O | C++20 with coroutines on Boost.Asio, pinned threads, own lock-free queue |
| Low latency and profiling | Google Benchmark, `perf`, Prometheus histogram, allocation test |
| FIX, WebSocket, HTTP, TLS | FIX session written in the repository, Boost.Beast clients, OpenSSL with a private CA |
| PostgreSQL correctness | serializable transactions with retry, deferred balance check, unique execution id |
| Schema changes on a live system | concurrent indexes, `NOT VALID` then `VALIDATE`, lock timeout, `EXPLAIN` plans |
| Incident response | runbook, and a post-mortem of a real failure during development |
| TypeScript, Node.js, Angular | Fastify backend with WebSocket fan-out, Angular 19 console |
| Linux and Windows | GCC in containers and MSVC in CI, both with warnings as errors |
| Testing | GoogleTest, AddressSanitizer, ThreadSanitizer, clang-tidy, PostgreSQL integration, Playwright |
| Cloud and infrastructure as code | Terraform for ECS Fargate, RDS, ALB, ECR, Secrets Manager, CloudWatch Logs |

## Screenshots

| | |
|---|---|
| Live console | ![Console](../proof/phase1-local/screenshots/01-console-live.png) |
| After the kill: gap detected, requested and filled | ![Recovery](../proof/phase1-local/screenshots/03-drill-recovery.png) |
| Latency and reconciliation in Grafana | ![Grafana](../proof/phase1-local/screenshots/02-grafana-latency.png) |
| The console on AWS | ![Cloud console](../proof/phase2-cloud/screenshots/01-cloud-console.png) |
| Grafana on AWS | ![Cloud Grafana](../proof/phase2-cloud/screenshots/02-cloud-grafana.png) |

## What was hard

- **Two gaps at once.** After a restart both sides are missing messages, and each may ignore the other's request because its number is too high. A resend request is therefore answered even above a gap, and the gateway repeats its TestRequest until the exchange has caught up.
- **A trigger that refused every fill.** One PostgreSQL function served two tables and read a column that only one of them has. The gateway stopped at the first fill on every start. Nothing was lost, because the refused message was never marked as processed. The [post-mortem](postmortem.md) has the details.
- **An error message that took the console down.** Boost adds a long source location to its error text. It overflowed a fixed event buffer, cut a JSON line in half and crashed the Node backend. Injected faults found it. Both sides are fixed: the gateway shortens and escapes the text, and the backend skips a line it cannot parse.
- **A recovery nobody could see.** The first drill on AWS recovered, but the console never showed it. The Node backend reconnected late, and by then new fills had pushed the recovery events out of the gateway's small replay buffer. Fills now leave that buffer first.
- **Sanitizer builds that took minutes.** GCC needed over four minutes for the coroutine code under AddressSanitizer. Splitting the protocol and pipeline code from the network code brought the sanitizer runs down to seconds.

## Cloud cost

The stack was up for 36 minutes, from the first resource to the last one destroyed. The estimate from public hourly prices is about US$0.15, and under US$0.50 with rounding and data transfer. It covers four Fargate tasks with half a vCPU and 1 GiB, one `db.t4g.micro` database, one load balancer and the public addresses. There is no NAT gateway, and every resource is removed by one script and checked by another.

## How to reproduce

```bash
scripts/dev-up.sh            # console on http://localhost:8088, Grafana on http://localhost:3300
scripts/drill.sh             # kill, restart, reconcile
scripts/test-all.sh          # every test layer
scripts/deploy.sh            # AWS, profile "deployer"
scripts/capture-proof.sh phase2-cloud
scripts/destroy.sh && scripts/verify-destroyed.sh
```

The [proof index](../proof/README.md) lists every artifact.
