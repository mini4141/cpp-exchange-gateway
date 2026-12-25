-- migrate: no-transaction
-- CONCURRENTLY builds each index without blocking writes on a live table. A failed build leaves an
-- invalid index behind, so it is dropped first and the file can be re-run.
DROP INDEX CONCURRENTLY IF EXISTS fills_cl_ord_id_idx;
CREATE INDEX CONCURRENTLY fills_cl_ord_id_idx ON fills (cl_ord_id);
-- Only a handful of orders are open at any time, so the partial index stays tiny.
DROP INDEX CONCURRENTLY IF EXISTS orders_open_idx;
CREATE INDEX CONCURRENTLY orders_open_idx ON orders (instrument_id, side)
  WHERE state IN ('pending_new', 'new', 'partially_filled');
DROP INDEX CONCURRENTLY IF EXISTS orders_recent_idx;
CREATE INDEX CONCURRENTLY orders_recent_idx ON orders (created_at DESC);
