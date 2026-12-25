#!/usr/bin/env bash
# Headline drill: SIGKILL the gateway while orders are open, let the exchange keep trading, start
# the gateway again and prove that the ledger equals the exchange's trade list.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/lib.sh
DOWN_SECONDS="${DOWN_SECONDS:-3}"
report() { curl -fsS "$CONSOLE_URL/api/reconciliation?graceMs=0"; }
open_orders() { report | json 'j.openOrders'; }
step() { echo; echo "== $(date -u +%H:%M:%S) $*"; }

has_open_orders() { [ "$(open_orders)" -ge 3 ]; }
wait_for 20 "open orders" has_open_orders
step "before: $(open_orders) orders open at the exchange, session row:"
sql -c "SELECT in_seq, out_seq FROM fix_sessions ORDER BY updated_at DESC LIMIT 1"

step "SIGKILL the gateway"
docker kill -s KILL ceg-gateway-1
sleep "$DOWN_SECONDS"
step "after ${DOWN_SECONDS}s down: the exchange has trades the ledger has not seen"
report | json '`exchange trades ${j.venueTrades}, ledger fills ${j.ledgerFills}, differences ${j.differences.length}`' | tee .local/drill-down.txt
MISSED="$(sed -E 's/.*differences //' .local/drill-down.txt)"
[ "$MISSED" -gt 0 ] || { echo "nothing was missed; run the drill again" >&2; exit 1; }

STARTED="$(date +%s%3N)"
step "start the gateway"
docker compose up -d --no-deps gateway 2>/dev/null
recovered() { curl -fsS "$CONSOLE_URL/api/events" | json "if(!j.some(e=>e.event==='fix_active'&&e.ts>$STARTED))process.exit(1)"; }
wait_for 30 "recovery" recovered
curl -fsS "$CONSOLE_URL/api/events" | json "j.filter(e=>e.event!=='fill_booked'&&e.ts>$STARTED).map(e=>JSON.stringify(e)).join('\n')"

step "stop new orders and let the open ones finish"
curl -fsS -X POST -H 'content-type: application/json' -d '{"on":true}' "$CONSOLE_URL/api/kill-switch"
quiet() { [ "$(open_orders)" = 0 ]; }
wait_for 20 "open orders to finish" quiet
sleep 1
step "reconciliation with no grace period"
report | tee .local/reconciliation.json
echo
DIFFERENCES="$(json 'j.differences.length' < .local/reconciliation.json)"
sql -c "SELECT count(*) AS fills, count(DISTINCT exec_id) AS distinct_executions, (SELECT sum(amount) FROM ledger_entries) AS ledger_sum FROM fills" \
    -c "SELECT state, count(*) FROM orders GROUP BY 1 ORDER BY 1"
curl -fsS -X POST -H 'content-type: application/json' -d '{"on":false}' "$CONSOLE_URL/api/kill-switch"
echo
[ "$DIFFERENCES" = 0 ] || { echo "DRILL FAILED: $DIFFERENCES differences"; exit 1; }
echo "DRILL PASSED: $MISSED missed trades recovered, 0 differences"
