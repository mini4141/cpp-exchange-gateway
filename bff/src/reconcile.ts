/** Compares the venue's trade list with the ledger. Pure, so it can be tested without services. */

export interface VenueTrade {
  exec_id: string;
  cl_ord_id: string;
  symbol: string;
  side: 'buy' | 'sell';
  qty: number;
  /** Integer in units of 0.0001. */
  price: number;
  at_ms: number;
}

export interface LedgerFill {
  exec_id: string;
  cl_ord_id: string;
  symbol: string;
  side: string;
  qty: number;
  /** numeric(18,4) as text, for example "101.2500". */
  price: string;
  /** Sum of the fill's ledger entries; anything but zero is a difference. */
  balance: string;
  /** Position entry of the fill, signed. */
  position_amount: string | null;
}

export interface Difference {
  exec_id: string;
  kind: 'missing_in_ledger' | 'not_at_venue' | 'mismatch' | 'unbalanced';
}

export interface Reconciliation {
  at: string;
  venueSession: string;
  venueTrades: number;
  ledgerFills: number;
  /** Venue trades too recent to have been booked; they are not counted as differences. */
  inFlight: number;
  differences: Difference[];
}

const scaled = (decimal: string): number => Number(decimal.replace('.', ''));

export function reconcile(
  venueSession: string,
  trades: VenueTrade[],
  fills: LedgerFill[],
  graceMs: number,
  nowMs: number,
): Reconciliation {
  const differences: Difference[] = [];
  const open = new Map(fills.map((fill) => [fill.exec_id, fill]));
  let inFlight = 0;

  for (const trade of trades) {
    const fill = open.get(trade.exec_id);
    if (!fill) {
      if (nowMs - trade.at_ms < graceMs) inFlight += 1;
      else differences.push({ exec_id: trade.exec_id, kind: 'missing_in_ledger' });
      continue;
    }
    open.delete(trade.exec_id);
    const notional = trade.price * trade.qty * (trade.side === 'buy' ? 1 : -1);
    const same =
      fill.cl_ord_id === trade.cl_ord_id &&
      fill.symbol === trade.symbol &&
      fill.side === trade.side &&
      fill.qty === trade.qty &&
      scaled(fill.price) === trade.price &&
      scaled(fill.position_amount ?? '0') === notional;
    if (!same) differences.push({ exec_id: trade.exec_id, kind: 'mismatch' });
    else if (Number(fill.balance) !== 0) differences.push({ exec_id: trade.exec_id, kind: 'unbalanced' });
  }
  for (const exec_id of open.keys()) differences.push({ exec_id, kind: 'not_at_venue' });

  return {
    at: new Date(nowMs).toISOString(),
    venueSession,
    venueTrades: trades.length,
    ledgerFills: fills.length,
    inFlight,
    differences,
  };
}
