#!/usr/bin/env bash
# Stops the stack and removes its containers, network and data volume.
set -euo pipefail
cd "$(dirname "$0")/.."
[ -f .env ] || export POSTGRES_PASSWORD=unused
docker compose down --volumes --remove-orphans
