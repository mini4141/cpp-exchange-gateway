#!/usr/bin/env bash
# Shared helpers. Sourced by the other scripts from the repo root.
export MSYS_NO_PATHCONV=1
CONSOLE_URL="${CONSOLE_URL:-http://localhost:8088}"
PLAYWRIGHT_IMAGE=mcr.microsoft.com/playwright:v1.66.1-noble

host_path() { if command -v cygpath >/dev/null; then cygpath -m "$1"; else echo "$1"; fi; }
sql() { docker compose exec -T postgres psql -U ceg -d ceg -v ON_ERROR_STOP=1 "$@"; }

# wait_for <seconds> <what> <command...>
wait_for() {
  local limit="$1" what="$2" i
  shift 2
  for ((i = 0; i < limit * 2; i++)); do
    if "$@" >/dev/null 2>&1; then return 0; fi
    sleep 0.5
  done
  echo "timed out waiting for $what" >&2
  return 1
}

# Removes what must not be published from text on stdin.
redact() {
  sed -E -e 's/(^|[^0-9])[0-9]{12}([^0-9]|$)/\1<account-id>\2/g' \
    -e 's/(AKIA|ASIA)[A-Z0-9]{16}/<access-key>/g' \
    -e 's#(postgres(ql)?://[^:]+:)[^@]+@#\1<password>@#g' \
    -e 's#([0-9]{1,3}\.){3}[0-9]{1,3}/32#<deployer-ip>/32#g'
}

# json <javascript expression over j>, reads JSON on stdin
json() { node -e 'let s="";process.stdin.on("data",d=>s+=d).on("end",()=>{const j=JSON.parse(s);console.log(eval(process.argv[1]))})' "$1"; }
