-- Plans of the queries that run while the gateway trades, on the live demo data.
\pset pager off
ANALYZE;
\echo '== duplicate check when a fill is booked: unique index on exec_id'
EXPLAIN (ANALYZE, BUFFERS) SELECT id FROM fills WHERE exec_id = (SELECT exec_id FROM fills ORDER BY id DESC LIMIT 1);
\echo '== open orders at start-up: partial index that holds only open orders'
SET enable_seqscan = off;
EXPLAIN (ANALYZE, BUFFERS) SELECT instrument_id, side FROM orders WHERE state IN ('pending_new', 'new', 'partially_filled');
RESET enable_seqscan;
\echo '== newest orders for the console: index on created_at instead of a sort'
EXPLAIN (ANALYZE, BUFFERS) SELECT cl_ord_id, state FROM orders ORDER BY created_at DESC LIMIT 40;
\echo '== fills of one order: index on cl_ord_id'
EXPLAIN (ANALYZE, BUFFERS) SELECT sum(qty) FROM fills WHERE cl_ord_id = (SELECT cl_ord_id FROM fills ORDER BY id DESC LIMIT 1);
\echo '== index sizes: the partial index stays small while orders grow'
SELECT indexrelname, pg_size_pretty(pg_relation_size(indexrelid)) AS size, idx_scan FROM pg_stat_user_indexes
WHERE relname IN ('orders', 'fills') ORDER BY 1;
\echo '== constraints'
SELECT conrelid::regclass AS "table", conname, convalidated FROM pg_constraint
WHERE conrelid IN ('orders'::regclass, 'fills'::regclass, 'ledger_entries'::regclass) AND contype <> 'n' ORDER BY 1, 2;
