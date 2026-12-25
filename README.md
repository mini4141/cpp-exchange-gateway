# C++ Exchange Gateway

[![CI](https://github.com/mini4141/cpp-exchange-gateway/actions/workflows/ci.yml/badge.svg)](https://github.com/mini4141/cpp-exchange-gateway/actions/workflows/ci.yml)

A C++20 trading gateway that must never lose or double-book a fill. It reads market data over a TLS WebSocket, trades a simple rule strategy over FIX 4.4 and books every fill into PostgreSQL in serializable transactions. An Angular console shows orders, positions, latency and reconciliation.

Kill the gateway while orders are open and start it again: it recovers the FIX session by sequence number and the ledger ends up equal to the exchange's own trade list. `scripts/drill.sh` proves it.

Everything talks to a simulator. There is no real exchange, market data or money.

```mermaid
flowchart LR
  SIM[Exchange simulator, Python] -->|TLS WebSocket| GW[C++ gateway]
  GW <-->|FIX 4.4| SIM
  GW -->|HTTPS reference data| SIM
  GW -->|serializable transactions| PG[(PostgreSQL ledger)]
  GW -->|event WebSocket| BFF[Node backend]
  BFF -->|trade list against ledger| PG
  BFF -->|WebSocket| UI[Angular console]
  GW --> PR[Prometheus] --> GF[Grafana]
```

## Quickstart

Needs Docker, Bash, curl, OpenSSL and Node.js. The first build compiles the C++ libraries and takes several minutes.

```bash
scripts/dev-up.sh      # console on http://localhost:8088, Grafana on http://localhost:3300
scripts/drill.sh       # kill, restart, reconcile
scripts/test-all.sh    # every test layer, or name some: scripts/test-all.sh unit integration
scripts/dev-down.sh    # removes containers and data
```

## How the pipeline works

| Thread | Work | Hands over through |
|---|---|---|
| market data | TLS WebSocket, gap detection | lock-free queue to strategy |
| strategy | quotes around the mid price, position limit, kill switch | lock-free queue to FIX |
| FIX | session, sequence numbers, orders, execution reports | lock-free queues to ledger and strategy |
| ledger | one serializable transaction per message | event queue to admin |
| admin | health, metrics, kill switch, JSON log, console events | |

The path from tick to order allocates no memory and does no logging or database work; `tests/hot_path_test.cpp` counts allocations.

## AWS

`scripts/deploy.sh` creates the stack with Terraform (ECS Fargate, ECR, RDS PostgreSQL, ALB, Secrets Manager, CloudWatch Logs) through the AWS profile `deployer`. It expects the images from `scripts/dev-up.sh`. `scripts/destroy.sh` removes everything and `scripts/verify-destroyed.sh` checks that nothing billable is left.

## More

- [Proof index](proof/README.md)
- [Project write-up](docs/PORTFOLIO.md)
- [Runbook](docs/runbook.md), [post-mortem](docs/postmortem.md), [decisions](docs/DECISIONS.md), [use of AI tools](docs/AI_USAGE.md)
