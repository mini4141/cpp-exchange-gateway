import fastifyStatic from '@fastify/static';
import fastifyWebsocket from '@fastify/websocket';
import Fastify, { type FastifyInstance } from 'fastify';
import { Counter, Gauge, Registry, collectDefaultMetrics } from 'prom-client';
import type { Hub } from './hub.js';
import { type Reconciliation, reconcile } from './reconcile.js';
import type { Store } from './store.js';
import type { Venue } from './venue.js';

export interface Dependencies {
  store: Pick<Store, 'orders' | 'positions' | 'fills' | 'saveRun'>;
  venue: Pick<Venue, 'trades'>;
  hub: Hub;
  setKillSwitch: (on: boolean) => Promise<void>;
  graceMs: number;
  staticDir?: string;
  logger?: boolean;
}

export interface App {
  server: FastifyInstance;
  /** Runs the reconciliation job once: stores the result, updates metrics and tells the consoles. */
  runReconciliation: () => Promise<Reconciliation>;
}

export async function buildApp(deps: Dependencies): Promise<App> {
  const server = Fastify({ logger: deps.logger ?? false, disableRequestLogging: true });
  const registry = new Registry();
  collectDefaultMetrics({ register: registry, prefix: 'bff_' });
  const registers = [registry];
  const differences = new Gauge({ name: 'reconciliation_differences', help: 'Differences in the last run', registers });
  const inFlight = new Gauge({ name: 'reconciliation_in_flight', help: 'Recent trades not booked yet', registers });
  const ledgerFills = new Gauge({ name: 'reconciliation_ledger_fills', help: 'Fills in the ledger', registers });
  const runs = new Counter({ name: 'reconciliation_runs_total', help: 'Finished runs', registers });
  new Gauge({
    name: 'console_clients',
    help: 'Open console WebSockets',
    registers,
    collect() {
      this.set(deps.hub.size);
    },
  });

  const compare = async (graceMs: number): Promise<Reconciliation & { openOrders: number }> => {
    // The session comes from the venue, the fills are read before the trades: a fill that is in the
    // ledger must then already be in the trade list.
    const { session } = await deps.venue.trades();
    const fills = await deps.store.fills(session);
    const venue = await deps.venue.trades();
    return { ...reconcile(session, venue.trades, fills, graceMs, Date.now()), openOrders: venue.open_orders };
  };

  const runReconciliation = async (): Promise<Reconciliation> => {
    const result = await compare(deps.graceMs);
    await deps.store.saveRun(result);
    differences.set(result.differences.length);
    inFlight.set(result.inFlight);
    ledgerFills.set(result.ledgerFills);
    runs.inc();
    deps.hub.publish('reconciliation', result);
    return result;
  };

  await server.register(fastifyWebsocket);
  server.get('/healthz', () => ({ status: 'ok' }));
  server.get('/metrics', async (_request, reply) => {
    await reply.type(registry.contentType).send(await registry.metrics());
  });
  server.get('/api/orders', () => deps.store.orders());
  server.get('/api/positions', () => deps.store.positions());
  server.get('/api/events', () => deps.hub.recentEvents());
  server.get<{ Querystring: { graceMs?: number } }>(
    '/api/reconciliation',
    { schema: { querystring: { type: 'object', properties: { graceMs: { type: 'integer', minimum: 0 } } } } },
    (request) => compare(request.query.graceMs ?? deps.graceMs),
  );
  server.post<{ Body: { on: boolean } }>(
    '/api/kill-switch',
    { schema: { body: { type: 'object', required: ['on'], properties: { on: { type: 'boolean' } } } } },
    async (request) => {
      await deps.setKillSwitch(request.body.on);
      return { on: request.body.on };
    },
  );
  server.get('/ws', { websocket: true }, (socket) => deps.hub.add(socket));
  if (deps.staticDir) await server.register(fastifyStatic, { root: deps.staticDir });

  return { server, runReconciliation };
}
