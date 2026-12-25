import { request } from 'node:https';
import type { VenueTrade } from './reconcile.js';

export interface VenueTrades {
  session: string;
  open_orders: number;
  trades: VenueTrade[];
}

/** HTTPS client that trusts only the venue's own CA. */
export class Venue {
  constructor(
    private readonly baseUrl: string,
    private readonly ca: string,
  ) {}

  trades(): Promise<VenueTrades> {
    return new Promise((resolve, reject) => {
      const req = request(new URL('/api/trades', this.baseUrl), { ca: this.ca, timeout: 5000 }, (res) => {
        const chunks: Buffer[] = [];
        res.on('data', (chunk: Buffer) => chunks.push(chunk));
        res.on('error', reject);
        res.on('end', () => {
          if (res.statusCode !== 200) {
            reject(new Error(`venue answered ${res.statusCode}`));
            return;
          }
          try {
            resolve(JSON.parse(Buffer.concat(chunks).toString('utf8')) as VenueTrades);
          } catch (error) {
            reject(error as Error);
          }
        });
      });
      req.on('timeout', () => req.destroy(new Error('venue timed out')));
      req.on('error', reject);
      req.end();
    });
  }
}
