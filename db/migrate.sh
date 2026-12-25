#!/bin/sh
# Applies db/migrations in order, once each. lock_timeout makes a migration give up quickly
# instead of queueing behind a long transaction and blocking every writer after it.
set -eu
: "${DATABASE_URL:?DATABASE_URL is required}"
DIR="$(dirname "$0")/migrations"
run() { psql "$DATABASE_URL" -v ON_ERROR_STOP=1 -qAt "$@"; }

run -c "CREATE TABLE IF NOT EXISTS schema_migrations (name text PRIMARY KEY, applied_at timestamptz NOT NULL DEFAULT now())"
for file in "$DIR"/*.sql; do
  name="$(basename "$file" .sql)"
  if [ -n "$(run -c "SELECT 1 FROM schema_migrations WHERE name = '$name'")" ]; then
    echo "skip   $name"
    continue
  fi
  record="INSERT INTO schema_migrations (name) VALUES ('$name')"
  attempt=1
  until
    if head -1 "$file" | grep -q 'no-transaction'; then
      PGOPTIONS='-c lock_timeout=2s' run -f "$file" && run -c "$record"
    else
      PGOPTIONS='-c lock_timeout=2s' run --single-transaction -f "$file" -c "$record"
    fi
  do
    [ "$attempt" -ge 5 ] && { echo "failed $name"; exit 1; }
    attempt=$((attempt + 1))
    sleep 2
  done
  echo "apply  $name"
done
