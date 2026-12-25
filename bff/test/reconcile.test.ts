import assert from 'node:assert/strict';
import { test } from 'node:test';
import { type LedgerFill, type VenueTrade, reconcile } from '../src/reconcile.js';

const trade = (n: number, at_ms = 0): VenueTrade => ({
  exec_id: `s-e${n}`, cl_ord_id: 's-1', symbol: 'ALFA', side: 'sell', qty: 4, price: 1_012_500, at_ms,
});
const fill = (n: number): LedgerFill => ({
  exec_id: `s-e${n}`, cl_ord_id: 's-1', symbol: 'ALFA', side: 'sell', qty: 4, price: '101.2500',
  balance: '0.0000', position_amount: '-405.0000',
});

test('matching books have no differences and a fresh trade is in flight', () => {
  const result = reconcile('s', [trade(1), trade(2, 9_000)], [fill(1)], 5_000, 10_000);
  assert.deepEqual(result.differences, []);
  assert.equal(result.inFlight, 1);
});

test('every kind of difference is reported', () => {
  const fills = [{ ...fill(2), qty: 5 }, { ...fill(3), balance: '0.0100' }, fill(4)];
  const result = reconcile('s', [trade(1), trade(2), trade(3)], fills, 0, 10_000);
  assert.deepEqual(result.differences.map((d) => d.kind), [
    'missing_in_ledger', 'mismatch', 'unbalanced', 'not_at_venue',
  ]);
});
