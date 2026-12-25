import { DatePipe, DecimalPipe } from '@angular/common';
import { ChangeDetectionStrategy, Component, computed, inject, signal } from '@angular/core';
import { FeedService, type GatewayEvent } from './feed.service';
import { LatencyChartComponent } from './latency-chart.component';

const FIX_LABELS: Record<string, string> = {
  active: 'Active',
  recovering: 'Recovering',
  logon_sent: 'Logging on',
  disconnected: 'Disconnected',
};

@Component({
  selector: 'app-root',
  imports: [DatePipe, DecimalPipe, LatencyChartComponent],
  changeDetection: ChangeDetectionStrategy.OnPush,
  templateUrl: './app.component.html',
  styleUrl: './app.component.css',
})
export class AppComponent {
  protected readonly feed = inject(FeedService);
  protected readonly error = signal('');

  protected readonly session = computed(() => {
    if (!this.feed.gatewayUp()) return { label: 'Gateway down', level: 'critical', icon: '✕' };
    const state = this.feed.snapshot()?.fix.state ?? 'disconnected';
    const label = FIX_LABELS[state] ?? state;
    return state === 'active' ? { label, level: 'good', icon: '●' } : { label, level: 'warning', icon: '▲' };
  });

  protected readonly verdict = computed(() => {
    const result = this.feed.reconciliation();
    if (!result) return { label: 'Waiting for the first run', level: 'warning', icon: '▲' };
    const count = result.differences.length;
    return count === 0
      ? { label: 'Ledger matches the exchange', level: 'good', icon: '●' }
      : { label: `${count} differences`, level: 'critical', icon: '✕' };
  });

  protected readonly openOrders = computed(
    () => this.feed.orders().filter((o) => ['pending_new', 'new', 'partially_filled'].includes(o.state)).length,
  );

  protected price(scaled: number): string {
    return (scaled / 10_000).toFixed(2);
  }

  protected words(text: string): string {
    return text.replaceAll('_', ' ');
  }

  protected details(event: GatewayEvent): string {
    return Object.entries(event)
      .filter(([key]) => !['type', 'level', 'ts', 'event'].includes(key))
      .map(([key, value]) => `${key} ${value}`)
      .join(', ');
  }

  protected async toggleKillSwitch(on: boolean): Promise<void> {
    try {
      await this.feed.setKillSwitch(on);
      this.error.set('');
    } catch (error) {
      this.error.set(error instanceof Error ? error.message : 'The gateway cannot be reached.');
    }
  }
}
