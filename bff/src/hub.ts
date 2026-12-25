import { WebSocket } from 'ws';

const RECENT_EVENTS = 100;
const MAX_BUFFERED_BYTES = 1_000_000;

/**
 * Fans one gateway stream out to every console. It keeps the last message of each kind and the
 * recent events, so a console that opens during a gateway restart still shows what happened.
 */
export class Hub {
  private readonly clients = new Set<WebSocket>();
  private readonly latest = new Map<string, string>();
  /** Fills and session events age separately: frequent fills must not push out a rare recovery. */
  private readonly fills: string[] = [];
  private readonly events: string[] = [];
  private lastEventTs = 0;

  constructor(private readonly onInvalid: (message: string) => void = () => undefined) {}

  add(client: WebSocket): void {
    for (const message of [...this.latest.values(), ...this.events, ...this.fills]) client.send(message);
    this.clients.add(client);
    client.on('close', () => this.clients.delete(client));
    client.on('error', () => this.clients.delete(client));
  }

  get size(): number {
    return this.clients.size;
  }

  recentEvents(): unknown[] {
    return [...this.events, ...this.fills].map((event) => JSON.parse(event) as unknown);
  }

  publish(type: string, payload: object): void {
    this.forward(type, JSON.stringify({ type, ...payload }));
  }

  private bufferFor(message: string): string[] {
    return message.includes('"event":"fill_booked"') ? this.fills : this.events;
  }

  private forward(type: string, message: string): void {
    if (type === 'event') {
      const recent = this.bufferFor(message);
      recent.push(message);
      if (recent.length > RECENT_EVENTS) recent.shift();
    } else {
      this.latest.set(type, message);
    }
    for (const client of this.clients) {
      // A console that cannot keep up misses updates instead of filling this process's memory.
      if (client.readyState === WebSocket.OPEN && client.bufferedAmount < MAX_BUFFERED_BYTES) client.send(message);
    }
  }

  /** Follows the gateway's event WebSocket and reconnects until the process ends. */
  follow(gatewayUrl: string): void {
    const socket = new WebSocket(`${gatewayUrl.replace(/^http/, 'ws')}/events`, { handshakeTimeout: 3000 });
    let watchdog: NodeJS.Timeout | undefined;
    const alive = (): void => {
      clearTimeout(watchdog);
      watchdog = setTimeout(() => socket.terminate(), 3000);
    };
    socket.on('open', () => {
      alive();
      this.publish('gateway', { up: true });
    });
    socket.on('message', (data) => {
      alive();
      const message = data.toString();
      let parsed: { type: string; ts: number };
      try {
        parsed = JSON.parse(message) as typeof parsed;
      } catch {
        this.onInvalid(message); // one bad line must not take every console down
        return;
      }
      if (parsed.type === 'event') {
        // After a reconnect to the same process the gateway repeats its recent events.
        if (parsed.ts <= this.lastEventTs && this.bufferFor(message).includes(message)) return;
        this.lastEventTs = Math.max(this.lastEventTs, parsed.ts);
      }
      this.forward(parsed.type, message);
    });
    socket.on('error', () => undefined); // 'close' always follows
    socket.on('close', () => {
      clearTimeout(watchdog);
      this.publish('gateway', { up: false });
      setTimeout(() => this.follow(gatewayUrl), 500);
    });
  }
}
