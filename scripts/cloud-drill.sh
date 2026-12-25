#!/usr/bin/env bash
# The headline drill on AWS: stop the gateway task, let ECS replace it, compare the books.
set -euo pipefail
cd "$(dirname "$0")/.."
source scripts/lib-aws.sh
CONSOLE_URL="$($TF output -raw console_url)"
report() { curl -fsS "$CONSOLE_URL/api/reconciliation?graceMs=0"; }
step() { echo; echo "== $(date -u +%H:%M:%S) $*"; }
summary='`exchange trades ${j.venueTrades}, ledger fills ${j.ledgerFills}, differences ${j.differences.length}, open orders ${j.openOrders}`'

TASK="$(aws ecs list-tasks --cluster ceg --service-name gateway --query 'taskArns[0]' --output text)"
step "before"; report | json "$summary"
has_open_orders() { [ "$(report | json 'j.openOrders')" -ge 3 ]; }
wait_for 20 "open orders" has_open_orders
STARTED="$(date +%s%3N)"
step "stop the gateway task"
aws ecs stop-task --cluster ceg --task "$TASK" --reason drill --query 'task.lastStatus' --output text
# More than a booking in progress: five trades behind means the gateway is really gone.
missing() { [ "$(report | json 'j.differences.length')" -ge 5 ]; }
wait_for 120 "trades the ledger has not seen" missing
step "the exchange kept trading while the gateway was away"; report | json "$summary"

recovered() { curl -fsS "$CONSOLE_URL/api/events" | json "if(!j.some(e=>e.event==='fix_active'&&e.ts>$STARTED))process.exit(1)"; }
wait_for 240 "ECS to replace the task and the session to recover" recovered
step "recovered"
curl -fsS "$CONSOLE_URL/api/events" | json "j.filter(e=>e.event!=='fill_booked'&&e.ts>$STARTED).map(e=>JSON.stringify(e)).join('\n')"

step "stop new orders and let the open ones finish"
curl -fsS -X POST -H 'content-type: application/json' -d '{"on":true}' "$CONSOLE_URL/api/kill-switch"
quiet() { [ "$(report | json 'j.openOrders')" = 0 ]; }
wait_for 20 "open orders to finish" quiet
sleep 2
step "reconciliation with no grace period"; report; echo
DIFFERENCES="$(report | json 'j.differences.length')"
curl -fsS -X POST -H 'content-type: application/json' -d '{"on":false}' "$CONSOLE_URL/api/kill-switch"; echo
[ "$DIFFERENCES" = 0 ] || { echo "DRILL FAILED: $DIFFERENCES differences"; exit 1; }
echo "DRILL PASSED: 0 differences"
