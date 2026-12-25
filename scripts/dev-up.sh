#!/usr/bin/env bash
# Builds and starts the whole stack; returns when the gateway trades.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/lib.sh
[ -f .env ] || echo "POSTGRES_PASSWORD=$(openssl rand -hex 16)" > .env
bash scripts/make-certs.sh
docker compose up -d --build
trading() { curl -fsS "$CONSOLE_URL/api/events" | grep -q fix_active; }
wait_for 60 "the FIX session" trading
echo "console  $CONSOLE_URL"
echo "grafana  http://localhost:3300"
