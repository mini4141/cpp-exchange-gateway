#!/usr/bin/env bash
# Runs Playwright in its official image. Usage: playwright.sh <args for "playwright test">
# Options by environment: NETWORK, and everything the config and capture files read.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/lib.sh
docker run --rm --ipc=host --label project=cpp-exchange-gateway --network "${NETWORK-ceg_default}" \
  -v "$(host_path "$PWD"):/repo" -v ceg_e2e_modules:/repo/e2e/node_modules -w /repo/e2e \
  -e BASE_URL -e GRAFANA_URL -e OUT_DIR -e REPORT -e SHOTS_DIR -e CONSOLE_NAME -e GRAFANA_NAME -e CHART_SECONDS \
  "$PLAYWRIGHT_IMAGE" bash -c '[ -d node_modules/@playwright/test ] || npm ci --no-audit --no-fund >/dev/null; npx playwright test "$@"' _ "$@"
