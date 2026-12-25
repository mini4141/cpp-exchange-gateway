# Runbook

Start with the console: the header shows the FIX session, the reconciliation panel shows whether the ledger can be trusted.

| Symptom | Check | Action |
|---|---|---|
| FIX session stays on "Recovering" | Session events in the console, or `fix_*` lines in the gateway log. A gap that is requested but never filled points at the venue. | Restart the gateway: it logs on again and asks from the last committed message. |
| FIX session is "Disconnected" | `fix_connection_closed` carries the reason. | The gateway retries twice a second. If the venue restarted, the gateway exits with code 3 and starts again with the new venue session. |
| Reconciliation shows differences | `GET /api/reconciliation` names each execution. `missing_in_ledger`: compare `gateway_ledger_queue_depth`. `mismatch`, `unbalanced` or `not_at_venue`: stop trading. | Use "Stop new orders". For missing fills, restart the gateway so that the venue resends them. Never write to `fills` or `ledger_entries` by hand. |
| p99 latency jumps | Grafana, tick-to-order panel. Compare with the tick rate and with `IDLE_STRATEGY`. | `sleep` adds up to 50 µs per hand-over. Use `spin` with free cores and set `PIN_CPUS`. |
| Serialization retries climb | `gateway_serialization_retries_total`. The gateway is the only writer, so a second one is running. | Stop the second gateway. The booked data is still correct: a retry repeats the whole transaction. |
| Market data gaps climb | `gateway_md_gaps_total` and `md_gap` events. | A snapshot is requested automatically. If it repeats, check the network to the venue. |
| Gateway exits with code 4 | The last log line names the thread and the error. | A database constraint refused data. Do not loop restarts; read the constraint name first. |

## Stop trading

Use "Stop new orders" in the console, or `POST /api/kill-switch` with `{"on": true}`. Open orders finish or expire within two seconds. The setting survives a restart.
