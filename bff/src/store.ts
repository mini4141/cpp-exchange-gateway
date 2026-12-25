import pg from 'pg';
import type { LedgerFill, Reconciliation } from './reconcile.js';

export interface OrderRow {
  clOrdId: string;
  symbol: string;
  side: string;
  qty: number;
  filled: number;
  price: string;
  state: string;
  updatedAt: Date;
}

export interface PositionRow {
  symbol: string;
  qty: number;
  cost: string;
}

/** Read models for the console. The gateway owns every table except reconciliation_runs. */
export class Store {
  private readonly pool: pg.Pool;

  constructor(url: string) {
    this.pool = new pg.Pool({ connectionString: url, max: 5 });
    this.pool.on('error', () => undefined); // an idle connection died; the next query opens another
  }

  async orders(limit = 40): Promise<OrderRow[]> {
    const { rows } = await this.pool.query<OrderRow>(
      `SELECT o.cl_ord_id AS "clOrdId", i.symbol, o.side, o.qty, o.price, o.state, o.updated_at AS "updatedAt",
              coalesce((SELECT sum(f.qty) FROM fills f WHERE f.cl_ord_id = o.cl_ord_id), 0)::int AS filled
       FROM orders o JOIN instruments i ON i.id = o.instrument_id
       ORDER BY o.created_at DESC LIMIT $1`,
      [limit],
    );
    return rows;
  }

  async positions(): Promise<PositionRow[]> {
    const { rows } = await this.pool.query<PositionRow>(
      `SELECT i.symbol,
              coalesce(sum(CASE o.side WHEN 'buy' THEN f.qty ELSE -f.qty END), 0)::int AS qty,
              coalesce(sum(CASE o.side WHEN 'buy' THEN f.qty ELSE -f.qty END * f.price), 0) AS cost
       FROM instruments i
       LEFT JOIN orders o ON o.instrument_id = i.id
       LEFT JOIN fills f ON f.cl_ord_id = o.cl_ord_id
       GROUP BY i.id ORDER BY i.id`,
    );
    return rows;
  }

  async fills(venueSession: string): Promise<LedgerFill[]> {
    const { rows } = await this.pool.query<LedgerFill>(
      `SELECT f.exec_id, f.cl_ord_id, i.symbol, o.side, f.qty, f.price, sum(e.amount) AS balance,
              max(e.amount) FILTER (WHERE e.account = 'position:' || i.symbol) AS position_amount
       FROM fills f
       JOIN orders o USING (cl_ord_id)
       JOIN instruments i ON i.id = o.instrument_id
       LEFT JOIN ledger_entries e ON e.fill_id = f.id
       WHERE f.exec_id LIKE $1 || '-%'
       GROUP BY f.id, o.side, i.symbol`,
      [venueSession],
    );
    return rows;
  }

  async saveRun(run: Reconciliation): Promise<void> {
    await this.pool.query(
      `INSERT INTO reconciliation_runs (venue_session, venue_trades, ledger_fills, in_flight, differences)
       VALUES ($1, $2, $3, $4, $5)`,
      [run.venueSession, run.venueTrades, run.ledgerFills, run.inFlight, run.differences.length],
    );
  }
}
