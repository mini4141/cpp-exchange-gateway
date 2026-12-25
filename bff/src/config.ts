import { readFileSync } from 'node:fs';

function required(name: string): string {
  const value = process.env[name];
  if (!value) throw new Error(`${name} is required`);
  return value;
}

export const config = {
  port: Number(process.env.PORT ?? 8080),
  gatewayUrl: required('GATEWAY_URL'),
  venueUrl: required('VENUE_URL'),
  databaseUrl: required('DATABASE_URL'),
  venueCa: process.env.TLS_CA_PEM ?? readFileSync(required('TLS_CA_FILE'), 'utf8'),
  staticDir: process.env.STATIC_DIR,
  reconcileEveryMs: Number(process.env.RECONCILE_EVERY_MS ?? 5000),
  graceMs: Number(process.env.RECONCILE_GRACE_MS ?? 5000),
};
