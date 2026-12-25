-- Adding a CHECK normally scans the table under an ACCESS EXCLUSIVE lock. NOT VALID takes the lock
-- only for an instant; 004 then validates existing rows under a lock that allows writes.
ALTER TABLE orders ADD CONSTRAINT orders_notional_limit CHECK (qty * price <= 1000000) NOT VALID;
