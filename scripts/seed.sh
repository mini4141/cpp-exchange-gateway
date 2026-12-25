#!/usr/bin/env bash
# Applies migrations and the instrument seed. dev-up.sh runs this as the "migrate" service.
set -euo pipefail
cd "$(dirname "$0")/.."
docker compose run --rm migrate
