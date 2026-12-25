# Post-mortem: the ledger refused every fill

An incident from the first full run of the local stack on 2026-12-25. No real money or exchange was involved.

## Summary

The gateway could trade but could not book a fill. It stopped at the first fill, was restarted by Docker, recovered the FIX session and stopped again at the next fill. No fill was lost or booked twice: the numbers of the refused messages were never committed, so the exchange resent them on every start.

## What was seen

- The gateway container was restarting with exit code 4.
- Its last log line named the ledger thread: `record "old" has no field "fill_id"`, raised in `check_fill_balanced()`.
- Each start logged a longer replay from the same place, for example `"fix_gap_filled","from":13,"to":86,"messages":74`. The start stayed at 13 because message 13 was the first fill.

## Root cause

One trigger function served two tables, `fills` and `ledger_entries`, and picked the row id in a single `CASE` expression. PL/pgSQL resolves every field of such an expression, including the branch that is not taken, and a row of `fills` has no `fill_id`. The check failed for every fill, correct or not.

The integration test for booking a fill would have caught this, but the stack was started before that test had run.

## Why no data was lost

- The fill and the inbound sequence number are written in one transaction. The refused transaction rolled both back.
- The gateway stops when a constraint refuses data. Skipping the message and carrying on would have moved the sequence number past an unbooked fill.

## Fix

- The trigger now chooses the id with `IF` and `ELSIF`, so only the matching branch is evaluated.
- CI runs the PostgreSQL integration tests before the full stack starts.

## What the restart drill adds

`scripts/drill.sh` turns the same recovery into a repeatable check: it kills the gateway with orders open, waits while the exchange keeps trading, starts it again and compares the books. The captured run is in `proof/phase1-local/logs/drill.txt`.
