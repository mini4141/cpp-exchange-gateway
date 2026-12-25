# SPECS.md: C++ Exchange Gateway

## 1. Summary

A gateway between a trading strategy and an exchange. It consumes market data, reacts with a simple spread rule, sends orders over FIX, keeps order state and books fills into a ledger that operators can trust. An Angular console shows orders, positions, latency and reconciliation.

**Demo story:**
1. Start the stack; the simulator publishes a book for five instruments over TLS WebSocket.
2. The strategy places FIX orders; fills arrive and appear in the console.
3. The benchmark and the dashboard show tick-to-order latency.
4. Kill the gateway with open orders and restart it; it logs on, asks for the missed messages and catches up.
5. The reconciliation report shows zero differences.

## 2. Requirement coverage matrix

Each row is a requirement found in the mapped jobs, in generic words (no company names). `Covered by` points to code or config. `Proof` points to a file in `proof/`.

| Requirement | Covered by | Proof |
|---|---|---|
| Senior modern C++ (C++17/20), clean and reliable code | `gateway/` | `phase1-local/tests/` |
| Multithreaded, asynchronous, event-driven programming | pipeline threads and lock-free queues | `tests/`, `logs/tsan.txt` |
| Low-latency performance work, profiling | Google Benchmark, `perf` record | `logs/benchmark.txt`, `logs/perf.txt` |
| FIX, WebSocket and HTTP exchange connectivity, TLS | `gateway/net/`, `gateway/fix/` | `logs/session.txt` |
| Trading strategy from rules | `gateway/strategy/` | console screenshot |
| Monitoring and production troubleshooting | metrics, Grafana, runbook | dashboard screenshot |
| Strong SQL and PostgreSQL: transactions, isolation levels | `db/`, `gateway/ledger/` | `logs/isolation.txt` |
| Schema design, constraints, indexes, lock-safe migrations, query plans | `db/migrations/` | `logs/explain.txt` |
| Distributed-system correctness: retries, idempotency, consistency | execution id dedupe, resend | drill log |
| Incident response and root-cause write-up | `docs/runbook.md`, `docs/postmortem.md` | drill log |
| JavaScript and TypeScript, Node.js | `bff/` | `tests/` |
| Angular with HTML5 and CSS3 | `console/` | screenshots |
| Linux, Windows with MSVC, Git, CI | CI matrix | CI run log |
| Testing suites maintained and extended | GoogleTest, sanitizers | test reports |
| Cloud on AWS, containers, IaC | `infra/` | `phase2-cloud/resources.txt` |

Mapped jobs (internal, kept out of the repo): 2, 12, 19. Headline items: C++, FIX/WebSocket/HTTP, PostgreSQL correctness, Angular with Node.js.

## 3. Architecture

```mermaid
flowchart LR
  SIM[Exchange simulator] -->|WebSocket market data| GW[C++ gateway]
  GW <-->|FIX 4.4| SIM
  GW -->|REST reference data| SIM
  GW -->|serializable tx| PG[(PostgreSQL ledger)]
  GW -->|event stream| BFF[Node BFF]
  BFF -->|WebSocket| UI[Angular console]
  GW --> PR[Prometheus] --> GF[Grafana]
```

## 4. Repository layout

```
gateway/        # C++: net/, fix/, strategy/, ledger/, main
bench/  tests/  # Google Benchmark, GoogleTest
simulator/      # Python exchange
bff/  console/  # Node.js and Angular
db/migrations/
infra/  scripts/  docs/  proof/
```

## 5. Features (end-to-end)

### F1: Market data intake
- TLS WebSocket client with reconnect and gap detection; REST call for instrument reference data.
- Book updates pass to the strategy through a lock-free queue.
- **Accept:** the console shows live best bid and ask, and a forced disconnect recovers.

### F2: FIX order session
- Logon, heartbeat, sequence numbers, resend request, NewOrderSingle and ExecutionReport.
- Order state machine with persisted sequence numbers.
- **Accept:** the session log shows a gap being requested and filled.

### F3: Rule strategy and risk limit
- Quote around the mid price with a max position and a kill switch from the console.
- **Accept:** turning the kill switch stops new orders within one second.

### F4: Ledger and reconciliation
- Balanced entries per fill, unique execution id, serializable transactions with retry.
- Reconciliation job compares the simulator trade list with the ledger and exports a report.
- **Accept:** the report shows zero differences after the drill.

### F5: Latency and resource measurement
- Timestamps at tick receipt and order send, histograms exposed to Prometheus, benchmark of the codec and queue.
- **Accept:** p50 and p99 are in `logs/benchmark.txt` and on the dashboard.

### F6: Operator console
- Orders, positions, latency chart, kill switch and reconciliation status over the BFF WebSocket.
- **Accept:** a Playwright test sees a fill appear and toggles the kill switch.

## 6. Data model

- `instruments(id, symbol, tick_size)`
- `orders(cl_ord_id, instrument_id, side, qty, price, state, updated_at)`
- `fills(exec_id unique, cl_ord_id, qty, price, at)`
- `ledger_entries(id, fill_id, account, amount)` with a check that each fill sums to zero
- `fix_sessions(sender, target, in_seq, out_seq)`

## 7. Interfaces

- **Exchange:** WebSocket market data, FIX 4.4 orders, REST reference data.
- **Gateway:** `/healthz`, `/metrics`, event WebSocket, `POST /kill-switch`.
- **BFF:** `GET /api/orders`, `GET /api/positions`, `GET /api/reconciliation`, `/ws`.

## 8. Test plan

| Layer | Test |
|---|---|
| unit | FIX encode/decode, order state machine, queue |
| performance | Google Benchmark of codec and queue; latency histogram from a run |
| sanitizers | ASan and TSan run of the pipeline |
| integration | fill booking against PostgreSQL, duplicate execution id ignored |
| e2e | Playwright: live fill and kill switch |
| headline | restart-and-reconcile drill |

## 9. Phase 1: Local

`docker compose` runs the simulator, gateway, PostgreSQL, BFF, console, Prometheus and Grafana. TLS certificates are generated into `.local/`.

- [ ] `tests/`: GoogleTest XML, sanitizer logs, Playwright report
- [ ] `logs/`: benchmark, perf, FIX session, drill, isolation demonstration, EXPLAIN plans
- [ ] `screenshots/`:
  - `01-console-live.png` book, orders and positions
  - `02-grafana-latency.png` p50 and p99 tick-to-order
  - `03-drill-recovery.png` gap recovery in the console
  - `04-reconciliation.png` zero differences

## 10. Phase 2: Cloud (AWS)

| Local | AWS |
|---|---|
| Docker Compose services | ECS Fargate services |
| PostgreSQL container | RDS PostgreSQL |
| local images | ECR |
| `.env` | Secrets Manager |
| container logs | CloudWatch Logs |

`scripts/deploy.sh`:
1. Apply Terraform (public subnets only, no NAT; database private).
2. Build and push images to ECR.
3. Run migrations as a one-off task and seed instruments.
4. Run the smoke test, the drill (stop the gateway task) and the console test against the ALB.

- [ ] `screenshots/01-cloud-console.png`, `02-cloud-grafana.png`
- [ ] `logs/cloud-drill.txt`, `resources.txt`

## 11. Phase 3: Destroy

`scripts/destroy.sh` scales services to 0, empties ECR, then `terraform destroy`. `verify-destroyed.sh` checks for no ECS cluster, ALB, RDS instance or snapshot, ECR repository, secret or log group.

## 12. Out of scope

No real venue, no kernel bypass, no risk model beyond one limit, no user accounts.
