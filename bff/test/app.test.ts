import assert from 'node:assert/strict';
import { test } from 'node:test';
import { buildApp } from '../src/app.js';
import { Hub } from '../src/hub.js';

test('the API runs a reconciliation, exposes it as a metric and forwards the kill switch', async () => {
  const switched: boolean[] = [];
  const { server, runReconciliation } = await buildApp({
    hub: new Hub(),
    graceMs: 0,
    store: { orders: async () => [], positions: async () => [], fills: async () => [], saveRun: async () => undefined },
    venue: {
      trades: async () => ({
        session: 's',
        open_orders: 0,
        trades: [{ exec_id: 's-e1', cl_ord_id: 's-1', symbol: 'ALFA', side: 'buy', qty: 1, price: 1, at_ms: 0 }],
      }),
    },
    setKillSwitch: async (on) => void switched.push(on),
  });

  await runReconciliation();
  const metrics = await server.inject('/metrics');
  assert.match(metrics.body, /^reconciliation_differences 1$/m);

  const report = await server.inject('/api/reconciliation');
  assert.equal(report.json().differences[0].kind, 'missing_in_ledger');

  const done = await server.inject({ method: 'POST', url: '/api/kill-switch', payload: { on: true } });
  assert.equal(done.statusCode, 200);
  assert.deepEqual(switched, [true]);
  const invalid = await server.inject({ method: 'POST', url: '/api/kill-switch', payload: {} });
  assert.equal(invalid.statusCode, 400);
  await server.close();
});
