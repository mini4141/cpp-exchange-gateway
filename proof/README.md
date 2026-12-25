# Proof index

Everything here is produced by `scripts/test-all.sh` and `scripts/capture-proof.sh`. Account ids, addresses and passwords are redacted.

## Phase 1: local

| Artifact | What it proves |
|---|---|
| [screenshots/01-console-live.png](phase1-local/screenshots/01-console-live.png) | Live book, orders, fills, positions and latency in the Angular console |
| [screenshots/02-grafana-latency.png](phase1-local/screenshots/02-grafana-latency.png) | p50 and p99 tick-to-order latency and the reconciliation gauge in Grafana |
| [screenshots/03-drill-recovery.png](phase1-local/screenshots/03-drill-recovery.png) | The console after the kill: gap detected, resend requested, gap filled, session active |
| [screenshots/04-reconciliation.png](phase1-local/screenshots/04-reconciliation.png) | Zero differences between the exchange and the ledger |
| [logs/drill.txt](phase1-local/logs/drill.txt) | The headline drill: SIGKILL with open orders, missed trades recovered, books equal |
| [logs/session.txt](phase1-local/logs/session.txt) | FIX gap requested and filled, market data gap and forced disconnect recovered, seen from both sides |
| [logs/gateway-fills.txt](phase1-local/logs/gateway-fills.txt) | Structured JSON log lines of booked fills |
| [logs/benchmark.txt](phase1-local/logs/benchmark.txt) | Codec, parser, strategy and queue timings, and p50 and p99 of the live run |
| [logs/perf.txt](phase1-local/logs/perf.txt) | CPU profile of the running gateway |
| [logs/isolation.txt](phase1-local/logs/isolation.txt) | A limit broken under READ COMMITTED and protected under SERIALIZABLE |
| [logs/explain.txt](phase1-local/logs/explain.txt) | Query plans, index sizes and validated constraints |
| [logs/asan.txt](phase1-local/logs/asan.txt), [logs/tsan.txt](phase1-local/logs/tsan.txt) | Unit and pipeline tests clean under AddressSanitizer, UBSan and ThreadSanitizer |
| [logs/clang-tidy.txt](phase1-local/logs/clang-tidy.txt) | No clang-tidy findings |
| [tests/gtest-unit.xml](phase1-local/tests/gtest-unit.xml) | FIX codec, session, order state, queue, strategy, pipeline, no allocation on the hot path |
| [tests/gtest-integration.xml](phase1-local/tests/gtest-integration.xml) | Booking against PostgreSQL: duplicate ignored, serialization failures retried, unbalanced fill refused |
| [tests/playwright.xml](phase1-local/tests/playwright.xml) | A new fill appears live; the kill switch stops new orders within one second |
| [tests/pytest.xml](phase1-local/tests/pytest.xml), [tests/bff.xml](phase1-local/tests/bff.xml) | Simulator replay, reconciliation rules and backend API |
| [logs/ci-run.txt](phase1-local/logs/ci-run.txt) | The CI run on `main`: Linux, Windows with MSVC, services and the full stack |

## Phase 2: AWS

| Artifact | What it proves |
|---|---|
| [resources.txt](phase2-cloud/resources.txt) | Every resource created by Terraform, running services, healthy targets, the private database |
| [screenshots/01-cloud-console.png](phase2-cloud/screenshots/01-cloud-console.png) | The console trading on Fargate |
| [screenshots/02-cloud-grafana.png](phase2-cloud/screenshots/02-cloud-grafana.png) | The dashboard on AWS, with the drill visible |
| [logs/cloud-drill.txt](phase2-cloud/logs/cloud-drill.txt) | The gateway task stopped and replaced by ECS, books equal afterwards |
| [tests/playwright.xml](phase2-cloud/tests/playwright.xml) | The same end-to-end tests against the load balancer |
| [logs/cloudwatch-gateway.txt](phase2-cloud/logs/cloudwatch-gateway.txt) | CloudWatch Logs of the gateway; the simulator and console logs are next to it |

## Phase 3: destroy

| Artifact | What it proves |
|---|---|
| [verify-destroyed.txt](phase3-destroy/verify-destroyed.txt) | Direct checks find nothing billable left |
