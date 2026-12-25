# Progress

## Machine baseline (2026-12-25, before the build)

- Free on C: 44 GB of 238 GB. `docker_data.vhdx`: 10.55 GB.
- Docker: 3 images (2.84 GB), 3 containers, 10 volumes (885 MB), 0 B build cache, network `kind` present, no kind cluster.
- Containers: `roblox-trend-analytics-postgres-1`, `casebook-embeddings`, `casebook-vector-db`.
- Terraform plugin cache: aws 5.100.0 and 6.74.0, random 3.9.1.

## Phases

- [x] Phase 0, scaffold
- [ ] Phase 1, local
- [ ] Phase 2, cloud showcase
- [ ] Phase 3, destroy
- [ ] Phase 4, write-up

## Coverage (SPECS.md section 2)

- [ ] Modern C++20: `gateway/`
- [ ] Multithreaded, event-driven pipeline: `gateway/core/`, `logs/tsan.txt`
- [ ] Low-latency work and profiling: `logs/benchmark.txt`, `logs/perf.txt`
- [ ] FIX, WebSocket, HTTP, TLS: `gateway/fix/`, `gateway/net/`, `logs/session.txt`
- [ ] Rule strategy: `gateway/strategy/`
- [ ] Monitoring and troubleshooting: `observability/`, `docs/runbook.md`
- [ ] PostgreSQL transactions and isolation: `gateway/ledger/`, `logs/isolation.txt`
- [ ] Schema, constraints, indexes, lock-safe migrations, plans: `db/migrations/`, `logs/explain.txt`
- [ ] Retries, idempotency, consistency: drill log
- [ ] Incident response and root cause: `docs/runbook.md`, `docs/postmortem.md`
- [ ] TypeScript and Node.js: `bff/`
- [ ] Angular, HTML5, CSS3: `console/`
- [ ] Linux and Windows MSVC, Git, CI: `.github/workflows/ci.yml`
- [ ] GoogleTest and sanitizers: test reports
- [ ] AWS, containers, IaC: `infra/`, `phase2-cloud/resources.txt`

## Phase 1 proof (SPECS.md section 9)

- [ ] `tests/`: GoogleTest XML, sanitizer logs, Playwright report
- [ ] `logs/`: benchmark, perf, FIX session, drill, isolation demonstration, EXPLAIN plans
- [ ] `screenshots/01-console-live.png`
- [ ] `screenshots/02-grafana-latency.png`
- [ ] `screenshots/03-drill-recovery.png`
- [ ] `screenshots/04-reconciliation.png`

## Phase 2 proof (SPECS.md section 10)

- [ ] `screenshots/01-cloud-console.png`, `02-cloud-grafana.png`
- [ ] `logs/cloud-drill.txt`, `resources.txt`

## Phase 3 (SPECS.md section 11)

- [ ] `scripts/destroy.sh`, `phase3-destroy/verify-destroyed.txt` with nothing left
