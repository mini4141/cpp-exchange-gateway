import { buildApp } from './app.js';
import { config } from './config.js';
import { Hub } from './hub.js';
import { Store } from './store.js';
import { Venue } from './venue.js';

const hub = new Hub((message) => server.log.warn({ message }, 'gateway message is not valid JSON'));
const store = new Store(config.databaseUrl);

const { server, runReconciliation } = await buildApp({
  hub,
  store,
  venue: new Venue(config.venueUrl, config.venueCa),
  graceMs: config.graceMs,
  logger: true,
  ...(config.staticDir ? { staticDir: config.staticDir } : {}),
  setKillSwitch: async (on) => {
    const response = await fetch(`${config.gatewayUrl}/kill-switch`, {
      method: 'POST',
      body: JSON.stringify({ on }),
      signal: AbortSignal.timeout(2000),
    });
    if (!response.ok) throw new Error(`gateway answered ${response.status}`);
  },
});

/** Repeats a job without ever running it twice at the same time. */
function every(ms: number, name: string, job: () => Promise<unknown>): void {
  const run = async (): Promise<void> => {
    try {
      await job();
    } catch (error) {
      server.log.warn({ job: name, err: error }, 'job failed');
    }
    setTimeout(() => void run(), ms);
  };
  void run();
}

hub.follow(config.gatewayUrl);
every(config.reconcileEveryMs, 'reconciliation', runReconciliation);
every(500, 'orders', async () => {
  if (hub.size > 0) hub.publish('orders', { orders: await store.orders() });
});

await server.listen({ port: config.port, host: '0.0.0.0' });
