CREATE TABLE instruments (
  id         smallint PRIMARY KEY,
  symbol     text NOT NULL UNIQUE,
  tick_size  numeric(18,4) NOT NULL CHECK (tick_size > 0)
);

-- One row per venue session. in_seq is the last inbound message whose effects are committed;
-- out_seq is the highest outbound number the gateway may use before it reserves more.
CREATE TABLE fix_sessions (
  sender         text NOT NULL,
  target         text NOT NULL,
  venue_session  text NOT NULL,
  in_seq         bigint NOT NULL DEFAULT 0 CHECK (in_seq >= 0),
  out_seq        bigint NOT NULL DEFAULT 0 CHECK (out_seq >= 0),
  updated_at     timestamptz NOT NULL DEFAULT now(),
  PRIMARY KEY (sender, target, venue_session)
);

CREATE TABLE orders (
  cl_ord_id      text PRIMARY KEY,
  instrument_id  smallint NOT NULL REFERENCES instruments (id),
  side           text NOT NULL CHECK (side IN ('buy', 'sell')),
  qty            integer NOT NULL CHECK (qty > 0),
  price          numeric(18,4) NOT NULL CHECK (price > 0),
  state          text NOT NULL CHECK (state IN ('pending_new', 'new', 'partially_filled', 'filled',
                                                'canceled', 'expired', 'rejected', 'not_received')),
  created_at     timestamptz NOT NULL DEFAULT now(),
  updated_at     timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE fills (
  id         bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  exec_id    text NOT NULL UNIQUE,              -- the venue's id: the idempotency key
  cl_ord_id  text NOT NULL REFERENCES orders (cl_ord_id),
  qty        integer NOT NULL CHECK (qty > 0),
  price      numeric(18,4) NOT NULL CHECK (price > 0),
  at         timestamptz NOT NULL DEFAULT now()
);

CREATE TABLE ledger_entries (
  id       bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  fill_id  bigint NOT NULL REFERENCES fills (id),
  account  text NOT NULL,                       -- cash, fees or position:<symbol>
  amount   numeric(20,4) NOT NULL,
  UNIQUE (fill_id, account)
);

-- Double entry: at commit, every fill must have entries and they must sum to zero.
CREATE FUNCTION check_fill_balanced() RETURNS trigger LANGUAGE plpgsql AS $$
DECLARE
  target  bigint;
  entries bigint;
  total   numeric;
BEGIN
  IF TG_TABLE_NAME = 'fills' THEN
    target := NEW.id;
  ELSIF TG_OP = 'DELETE' THEN
    target := OLD.fill_id;
  ELSE
    target := NEW.fill_id;
  END IF;
  SELECT count(*), coalesce(sum(amount), 0) INTO entries, total FROM ledger_entries WHERE fill_id = target;
  IF entries < 2 OR total <> 0 THEN
    RAISE EXCEPTION 'fill % is not balanced: % entries, sum %', target, entries, total
      USING ERRCODE = 'check_violation';
  END IF;
  RETURN NULL;
END $$;

CREATE CONSTRAINT TRIGGER fill_is_balanced AFTER INSERT ON fills
  DEFERRABLE INITIALLY DEFERRED FOR EACH ROW EXECUTE FUNCTION check_fill_balanced();
CREATE CONSTRAINT TRIGGER entries_are_balanced AFTER INSERT OR UPDATE OR DELETE ON ledger_entries
  DEFERRABLE INITIALLY DEFERRED FOR EACH ROW EXECUTE FUNCTION check_fill_balanced();

CREATE TABLE gateway_controls (
  only_row     boolean PRIMARY KEY DEFAULT true CHECK (only_row),
  kill_switch  boolean NOT NULL DEFAULT false
);
INSERT INTO gateway_controls DEFAULT VALUES;

CREATE TABLE reconciliation_runs (
  id             bigint GENERATED ALWAYS AS IDENTITY PRIMARY KEY,
  at             timestamptz NOT NULL DEFAULT now(),
  venue_session  text NOT NULL,
  venue_trades   integer NOT NULL,
  ledger_fills   integer NOT NULL,
  in_flight      integer NOT NULL,
  differences    integer NOT NULL
);
