# CLAUDE.md — cpp-exchange-gateway

These are the engineering rules for Claude Code on this repository. You work **fully autonomously**. Don't stop to ask the user questions. When something is ambiguous, pick the simplest option that keeps every stack item in §2 covered. Record it in `docs/DECISIONS.md` (one line: date, decision, reason) and keep going. Read `SPECS.md` end to end before writing any code. It is the source of truth for features, architecture and proof.

## 1. Project at a glance

| | |
|---|---|
| Project | C++ Exchange Gateway: a C++20 trading gateway that takes market data over WebSocket, sends orders over FIX, books fills into a PostgreSQL ledger and is watched from an Angular console |
| Repo | public GitHub repo `cpp-exchange-gateway`. `origin` is already configured and the default branch is `main` |
| Target role | Senior C++ engineer for trading and real-time communication systems: low-latency multithreaded C++, FIX, WebSocket and HTTP connectivity, correct money-moving data in PostgreSQL, plus a light TypeScript and Angular operator UI |
| Pitch | An exchange connection has to be fast and must never lose or double-book a fill. A C++20 gateway reads a simulated exchange over WebSocket, trades a simple rule strategy over FIX and writes every fill to PostgreSQL in serializable transactions. The one provable behaviour is that killing the gateway mid-session and restarting it ends with a ledger that matches the exchange exactly, while tick-to-order latency is measured and published. |
| Cloud | AWS |
| Priority | **Breadth of the tech stack beats depth of business logic.** Every technology in §2 must appear in running code and be visible in the proof. Full validation, edge cases and complete domain rules are out of scope. |

## 2. Mandatory tech stack

| Area | Technology |
|---|---|
| Languages | C++20, TypeScript (strict), SQL, Python 3.12, Bash |
| Connectivity | Boost.Asio and Boost.Beast (WebSocket, HTTP), OpenSSL TLS, FIX 4.4 session and messages |
| Concurrency | multithreaded pipeline with lock-free single-producer queues, pinned threads |
| Build and quality | CMake, vcpkg, GoogleTest, Google Benchmark, ASan/TSan, clang-tidy |
| Platforms | Linux (containers, `perf`), Windows with Microsoft Visual C++ (CI build) |
| Data | PostgreSQL 16 (serializable ledger, constraints, indexes, lock-safe migrations, `EXPLAIN` plans) |
| Backend-for-frontend | Node.js 22 and TypeScript (Fastify, WebSocket fan-out) |
| Frontend | Angular 19 with HTML5 and CSS3 operator console |
| Simulator | Python exchange simulator (WebSocket market data, FIX acceptor, REST reference data) |
| Observability | Prometheus metrics, Grafana latency and reconciliation dashboard, structured JSON logs |
| Platform | Docker, Docker Compose |
| Cloud services | AWS ECS Fargate, ECR, RDS PostgreSQL, ALB, Secrets Manager, CloudWatch Logs |
| IaC and CI | Terraform, GitHub Actions (Linux and Windows matrix) |
| Docs | Markdown, Mermaid |

Don't swap an item for an alternative. If a library is unavailable or broken, use the closest equivalent and log the swap in `docs/DECISIONS.md`.

## 3. Environment

- The host is a **Windows 11 PC**. Claude Code's shell is Git Bash, and the container runtime is Docker Desktop (WSL2 backend). Write automation as POSIX `bash` scripts under `scripts/` and use forward-slash paths. Add a `.gitattributes` with `* text=auto eol=lf` so scripts keep LF line endings.
- Prerequisites: a C++20 toolchain (in a Linux build container; MSVC Build Tools for the Windows build), CMake, vcpkg, Node.js 22 with pnpm, Python 3.12, Docker Desktop, Terraform, AWS CLI. If one is missing, install it with `winget` or the official installer and record the version in `docs/DECISIONS.md`.
- The `gh` CLI is logged in to the owner's GitHub account. The AWS CLI v2 and Azure CLI are installed.
- Don't use Bitnami charts or images (their free catalogue has been retired). Use official upstream images and charts.

## 4. Cloud account rules

- Profile: **`deployer`** (shared by all projects; isolate by `cpp-exchange-gateway` in names and tags, and destroy only resources tagged or named for this project). Always pass it explicitly, either as `--profile deployer` or by exporting `AWS_PROFILE=deployer` inside the scripts. Never use the default profile or any other profile.
- Region: **`ap-southeast-2`** for everything except global services such as CloudFront and IAM.
- The profile has `PowerUserAccess` + `IAMFullAccess`. Start Phase 2 with `aws sts get-caller-identity --profile deployer`. If that fails, stop and write the reason at the top of `PROGRESS.md`.
- Tag every resource with `Project=cpp-exchange-gateway`, `Ephemeral=true`, `ManagedBy=<tool>` and `Owner=alvieirvansyah`.
- Use AWS only. Where a requirement names another hyperscaler, use the equivalent stated in `SPECS.md`.
- IaC: Terraform (`infra/`). Don't create resources by hand in the console: every cloud resource comes from code in `infra/`. Keep IaC state local and gitignored.
- Deployment runs **from this PC via scripts** (`scripts/deploy.sh`, `scripts/destroy.sh`). GitHub Actions only builds and tests, and never holds cloud credentials.

## 5. Phases and gates

Work strictly in order. A phase is done only when its proof exists (§8) and its items are ticked in `PROGRESS.md`. Commit and push at the end of every phase.

1. **Phase 0, scaffold.** Set up the repo layout from `SPECS.md` §4. Create `README.md`, `PROGRESS.md` (copy every checklist item from `SPECS.md` §2 and §9–§11 into it), `docs/DECISIONS.md`, `.gitignore`, `.gitattributes`, `.env.example` and the CI workflow.
2. **Phase 1, local.** Build every feature in `SPECS.md` §5. Everything runs on this PC with Docker and local tooling, and makes **no cloud calls**: use the local stand-ins listed in `SPECS.md`. Run the full test suite, then capture proof into `proof/phase1-local/`. Phase 1 counts as "ready for next" only when `scripts/test-all.sh` is green, the CI run on `main` is green, and the proof index is complete.
3. **Phase 2, cloud showcase.** Deploy with `scripts/deploy.sh`, run the smoke/e2e tests against the cloud endpoints and capture proof into `proof/phase2-cloud/`. Keep the stack alive only as long as capturing takes, with a target of **under 2 hours**.
4. **Phase 3, destroy.** Right after capturing, run `scripts/destroy.sh` and then `scripts/verify-destroyed.sh`, and save the output to `proof/phase3-destroy/`. This phase is **mandatory even if Phase 2 partly failed**. Never end a session with cloud resources running.
5. **Phase 4, write-up.** Write `docs/PORTFOLIO.md`. It needs the problem, an architecture diagram (Mermaid), a stack → requirement table, the key screenshots (relative links into `proof/`), what was hard, the approximate cloud cost and how to reproduce. This file becomes a technical page on alvieirvansyah.com.

## 6. Engineering rules

- Keep it simple and conventional: idiomatic layout for each language, small modules, no premature abstraction, no dead code.
- Configure through environment variables, with a committed `.env.example`. Real `.env` files are gitignored.
- **Never commit secrets.** That includes credentials, IaC state, `.terraform/`, `cdk.out/`, kubeconfigs, private keys and certificates. Generate local dev keys and certs into a gitignored `.local/` folder.
- Every HTTP service exposes a health endpoint (`/healthz` or the framework idiom) and logs structured JSON to stdout.
- Pin versions: commit lockfiles and pin container images to at least a minor tag.
- Use one command for each job:
  - `scripts/dev-up.sh` starts everything locally and `scripts/dev-down.sh` stops it.
  - `scripts/seed.sh` loads demo data. Start-up may run it automatically so that demos never start empty.
  - `scripts/test-all.sh` runs every test layer.
  - `scripts/capture-proof.sh <phase>` captures the proof for a phase.
- Keep `README.md` current. It covers what the project is, the architecture diagram, a quickstart, deploy/destroy, a link to `proof/README.md` and `docs/PORTFOLIO.md`, and the CI badge.
- Leave the machine as you found it: when the work ends, remove this project's containers, volumes, images, kind clusters, build output and the cache growth, as in `guide/OPERATIONS-GUIDE.md` ("Disk stays the same"). Keep source, `proof/` and `docs/`.
- Don't put any hiring company's name anywhere in the repo. Describe the target role generically.
- `docs/AI_USAGE.md`: briefly note how AI coding tools were used and how their output was reviewed and tested.

## 7. Testing rules

- Tests are **shallow by design**: one happy-path test per feature or flow is enough. Don't write exhaustive validation or edge-case tests.
- Required layers: GoogleTest unit tests (FIX codec, order state, queue), Google Benchmark for the hot path, sanitizer runs, one Testcontainers-style integration against PostgreSQL, a Playwright console test, and the headline restart-and-reconcile drill.
- `scripts/test-all.sh` runs every local layer and exits non-zero on failure. CI runs every layer that doesn't need the cloud.
- Save test output as files (JUnit XML, an HTML report or a plain log) under the current phase's `proof/.../tests/`.

## 8. Proof rules

Proof is the deliverable. Use this folder layout:

```
proof/
  README.md                 # index: each artifact on one line, with what it proves
  phase1-local/
    screenshots/            # PNG, named NN-what-it-shows.png
    logs/                   # captured service logs and CLI output
    tests/                  # test reports
  phase2-cloud/
    screenshots/  logs/  tests/
    resources.txt           # deployed cloud resources (from IaC outputs / describe calls)
  phase3-destroy/
    verify-destroyed.txt
```

- Capture screenshots with a script (`scripts/capture-proof.sh`, driving Playwright headless), never by hand, so they can be reproduced. The screenshots listed in `SPECS.md` are the minimum.
- There is no cloud console login, so render cloud-side visuals from the CLI (metric graph images where the CLI offers them, otherwise `describe`/`list` output saved as logs).
- Before saving logs or CLI output, redact account/subscription/project IDs, access keys, tokens, passwords and the deployer's public IP.
- Proof must show the system **working**, with real data flowing through it, and not just "deployed".

## 9. Cost and safety guardrails

- Use the smallest viable sizes: Fargate tasks of 0.5 vCPU and 1 GiB (gateway, simulator, console), RDS db.t4g.micro single-AZ, one ALB, ECR with force delete.
- **No NAT gateways or firewall appliances.** Also no HA or multi-zone databases, provisioned IOPS, reserved capacity, domains, or Marketplace subscriptions.
- Databases: delete protection off, skip the final snapshot, minimal backup retention. Buckets and registries are force-destroyable. Log retention 1 day, created by IaC so it is destroyed with it.
- Public app endpoints are fine for the showcase. Keep databases private. Don't open SSH or database ports to the internet and don't use SSH at all.
- Don't send real emails or SMS, and don't call paid third-party APIs. Anything external is mocked unless `SPECS.md` says otherwise.
- `scripts/destroy.sh` must be idempotent and safe to re-run. It first removes anything that would block the destroy (scale the ECS services to 0 and empty the ECR repositories).
- `scripts/verify-destroyed.sh` lists anything still tagged `Project=cpp-exchange-gateway` through the tagging API and runs the specific checks in `SPECS.md` §11. It exits non-zero if anything billable remains. Tag/label indexes can lag by minutes, so confirm each hit with a direct describe call before failing.

## 10. Git and CI

- Use Conventional Commits (`feat:`, `fix:`, `test:`, `docs:`, `infra:`, `chore:`). Commit small and often, and push to `origin main` at least at the end of every phase.
- `.github/workflows/ci.yml` runs build, lint and the cloud-free tests on every push and pull request. Keep it green.
- Never force-push `main`. Never commit build output, dependency folders (`node_modules`, `target`, `bin`, `obj`, `.venv`) or state files.

## 11. Project-specific rules

- Headline: the drill kills the gateway while orders are open, restarts it, recovers the FIX session by sequence numbers and ends with zero differences between the exchange trade list and the ledger.
- Every fill is booked idempotently (unique exchange execution id) inside a serializable transaction with balanced double entries; serialization failures are retried and counted.
- The hot path allocates no memory after warm-up and does not log synchronously; publish p50 and p99 tick-to-order latency with the machine and build flags stated, and never present container numbers as exchange-grade latency.
- The FIX layer is written in this repo (logon, heartbeat, resend request, new order, execution report only) so that it can be explained line by line.
- No real exchange, market data or money: everything talks to the simulator.

## 12. Definition of done

- [ ] Every stack item in §2 is used in running code. Cross-check with the coverage matrix in `SPECS.md` §2 and tick each row in `PROGRESS.md`.
- [ ] Phase 1 proof is complete, and all tests are green locally and in CI.
- [ ] Phase 2 proof is complete: cloud screenshots, a cloud test run and the resource list.
- [ ] Phase 3: everything is destroyed and `verify-destroyed.txt` shows nothing billable left.
- [ ] `docs/PORTFOLIO.md` and `README.md` are written, and everything is committed and pushed.
