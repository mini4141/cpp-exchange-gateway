#!/usr/bin/env bash
# Shows why bookings are SERIALIZABLE: two sessions each check the same limit and then act on it.
# Under READ COMMITTED both commit and the limit is broken; under SERIALIZABLE one gets 40001.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/lib.sh
run() {
  local level="$1"
  sql -q -c "DROP TABLE IF EXISTS demo_exposure" -c "CREATE TABLE demo_exposure (id serial PRIMARY KEY, qty int NOT NULL)" \
    -c "INSERT INTO demo_exposure (qty) VALUES (60)" 2>/dev/null
  echo "== $level: limit 100, exposure 60, two sessions each add 30 if there is room"
  for session in A B; do
    sql -c "BEGIN ISOLATION LEVEL $level" \
      -c "SELECT '$session sees ' || sum(qty) || ', room for 30: ' || (sum(qty) + 30 <= 100) AS decision FROM demo_exposure" \
      -c "SELECT pg_sleep(1)" -c "INSERT INTO demo_exposure (qty) VALUES (30)" -c "COMMIT" -t -A 2>&1 |
      grep -E 'sees|COMMIT|ERROR|HINT' | sed "s/^/[$session] /" &
  done
  wait
  echo "exposure afterwards: $(sql -tA -c "SELECT sum(qty) FROM demo_exposure") (limit 100)"
  echo
}
run "READ COMMITTED"
run "SERIALIZABLE"
sql -q -c "DROP TABLE demo_exposure"
