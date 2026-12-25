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
# ECS needs about a minute to stop and replace the task, but the gateway itself is away only briefly.
# So the books are sampled all the way through and the largest gap is reported.
recovered() { curl -fsS "$CONSOLE_URL/api/events" | json "if(!j.some(e=>e.event==='fix_active'&&e.ts>$STARTED))process.exit(1)" >/dev/null; }
WORST=0
for ((i = 0; i < 300; i++)); do
  NOW="$(report)" && COUNT="$(json 'j.differences.length' <<<"$NOW")" || continue
  if [ "$COUNT" -gt "$WORST" ]; then WORST="$COUNT"; WORST_AT="$(date -u +%H:%M:%S)"; WORST_REPORT="$NOW"; fi
  recovered 2>/dev/null && break
  sleep 0.2
done
recovered || { echo "DRILL FAILED: the session did not recover"; exit 1; }
# One difference is normal: a trade whose booking is still on its way.
[ "$WORST" -ge 2 ] || { echo "DRILL FAILED: no trade was missed, so nothing was proven"; exit 1; }
step "largest gap while the gateway was away, at $WORST_AT"; json "$summary" <<<"$WORST_REPORT"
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
