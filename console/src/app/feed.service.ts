import { Injectable, signal } from '@angular/core';

export interface Book {
  symbol: string;
  bid: number;
  ask: number;
  bidQty: number;
  askQty: number;
  position: number;
}

export interface Snapshot {
  type: 'snapshot';
  ts: number;
  venueSession: string;
  fix: { state: string; inSeq: number; outSeq: number; gaps: number; replayed: number };
  marketData: { connected: boolean; gaps: number; connects: number };
  killSwitch: boolean;
  latency: { p50Us: number; p99Us: number; samples: number };
  books: Book[];
}

export interface GatewayEvent {
  type: 'event';
  ts: number;
  event: string;
  [field: string]: string | number | boolean;
}

export interface Order {
  clOrdId: string;
  symbol: string;
  side: string;
  qty: number;
  filled: number;
  price: string;
  state: string;
  updatedAt: string;
}

export interface Reconciliation {
  type: 'reconciliation';
  at: string;
  venueSession: string;
  venueTrades: number;
  ledgerFills: number;
  inFlight: number;
  differences: { exec_id: string; kind: string }[];
}

export interface LatencyPoint {
  ts: number;
  p50: number;
  p99: number;
}

type Message =
  | Snapshot
  | GatewayEvent
  | Reconciliation
  | { type: 'orders'; orders: Order[] }
  | { type: 'gateway'; up: boolean };

const HISTORY_SECONDS = 120;
const MAX_EVENTS = 100;

/** Holds the live state of the gateway, fed by one WebSocket that reconnects by itself. */
@Injectable({ providedIn: 'root' })
export class FeedService {
  readonly snapshot = signal<Snapshot | null>(null);
  readonly gatewayUp = signal(false);
  readonly orders = signal<Order[]>([]);
  readonly reconciliation = signal<Reconciliation | null>(null);
  readonly latency = signal<LatencyPoint[]>([]);
  readonly fills = signal<GatewayEvent[]>([]);
  readonly sessionEvents = signal<GatewayEvent[]>([]);

  constructor() {
    this.connect();
  }

  async setKillSwitch(on: boolean): Promise<void> {
    const response = await fetch('/api/kill-switch', {
      method: 'POST',
      headers: { 'content-type': 'application/json' },
      body: JSON.stringify({ on }),
    });
    if (!response.ok) throw new Error(`The gateway did not accept the change (${response.status}).`);
  }

  private connect(): void {
    const socket = new WebSocket(`${location.origin.replace(/^http/, 'ws')}/ws`);
    socket.onopen = () => {
      // The backend repeats the recent events on every connection.
      this.fills.set([]);
      this.sessionEvents.set([]);
    };
    socket.onmessage = (message: MessageEvent<string>) => this.handle(JSON.parse(message.data) as Message);
    socket.onclose = () => {
      this.gatewayUp.set(false);
      setTimeout(() => this.connect(), 1000);
    };
  }

  private handle(message: Message): void {
    switch (message.type) {
      case 'snapshot':
        this.snapshot.set(message);
        this.record(message);
        break;
      case 'event':
        (message.event === 'fill_booked' ? this.fills : this.sessionEvents).update((events) =>
          [message, ...events].slice(0, MAX_EVENTS),
        );
        break;
      case 'orders':
        this.orders.set(message.orders);
        break;
      case 'reconciliation':
        this.reconciliation.set(message);
        break;
      case 'gateway':
        this.gatewayUp.set(message.up);
        break;
    }
  }

  private record({ ts, latency }: Snapshot): void {
    const last = this.latency().at(-1);
    if (latency.samples === 0 || (last && ts - last.ts < 1000)) return;
    this.latency.update((points) =>
      [...points, { ts, p50: latency.p50Us, p99: latency.p99Us }].filter((p) => ts - p.ts <= HISTORY_SECONDS * 1000),
    );
  }
}
