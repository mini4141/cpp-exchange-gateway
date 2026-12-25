import { DatePipe, DecimalPipe } from '@angular/common';
import { ChangeDetectionStrategy, Component, computed, input, signal } from '@angular/core';
import type { LatencyPoint } from './feed.service';

const WIDTH = 640;
const HEIGHT = 200;
const LEFT = 44;
const RIGHT = 60;
const TOP = 12;
const BOTTOM = 22;

function niceMax(value: number): number {
  const power = 10 ** Math.floor(Math.log10(Math.max(value, 1)));
  return ([1, 2, 5, 10].find((step) => step * power >= value) ?? 10) * power;
}

/** p50 and p99 of the last two minutes on one microsecond axis, with a crosshair and a table view. */
@Component({
  selector: 'app-latency-chart',
  imports: [DatePipe, DecimalPipe],
  changeDetection: ChangeDetectionStrategy.OnPush,
  template: `
    <div class="legend">
      <span><i class="key p50"></i>p50</span>
      <span><i class="key p99"></i>p99</span>
      <button type="button" (click)="table.set(!table())">{{ table() ? 'Show chart' : 'Show table' }}</button>
    </div>
    @if (table()) {
      <div class="scroll">
        <table>
          <thead><tr><th>Time</th><th class="num">p50 µs</th><th class="num">p99 µs</th></tr></thead>
          <tbody>
            @for (p of newestFirst(); track p.ts) {
              <tr><td>{{ p.ts | date: 'HH:mm:ss' }}</td><td class="num">{{ p.p50 | number: '1.1-1' }}</td><td class="num">{{ p.p99 | number: '1.1-1' }}</td></tr>
            }
          </tbody>
        </table>
      </div>
    } @else {
      <svg [attr.viewBox]="viewBox" role="img" aria-label="Tick-to-order latency, p50 and p99 in microseconds"
           (pointermove)="onMove($event)" (pointerleave)="hovered.set(null)">
        @for (g of view().grid; track g.value) {
          <line class="grid" [attr.x1]="left" [attr.x2]="plotRight" [attr.y1]="g.y" [attr.y2]="g.y" />
          <text class="axis" [attr.x]="left - 6" [attr.y]="g.y + 4" text-anchor="end">{{ g.value }}</text>
        }
        <text class="axis" [attr.x]="left" [attr.y]="height - 6">2 min ago</text>
        <text class="axis" [attr.x]="plotRight" [attr.y]="height - 6" text-anchor="end">now</text>
        <path class="line p50" [attr.d]="view().p50" />
        <path class="line p99" [attr.d]="view().p99" />
        @if (view().ends; as ends) {
          <text class="label" [attr.x]="plotRight + 6" [attr.y]="ends.p50 + 4">p50</text>
          <text class="label" [attr.x]="plotRight + 6" [attr.y]="ends.p99 + 4">p99</text>
        }
        @if (hover(); as h) {
          <line class="crosshair" [attr.x1]="h.x" [attr.x2]="h.x" [attr.y1]="top" [attr.y2]="height - bottom" />
          <circle class="dot p50" r="4" [attr.cx]="h.x" [attr.cy]="h.y50" />
          <circle class="dot p99" r="4" [attr.cx]="h.x" [attr.cy]="h.y99" />
        }
      </svg>
      <p class="readout" aria-live="off">
        @if (hover(); as h) {
          {{ h.point.ts | date: 'HH:mm:ss' }} · p50 {{ h.point.p50 | number: '1.1-1' }} µs · p99 {{ h.point.p99 | number: '1.1-1' }} µs
        } @else {
          Microseconds from tick receipt to order written, 10-second window.
        }
      </p>
    }
  `,
  styleUrl: './latency-chart.component.css',
})
export class LatencyChartComponent {
  readonly points = input.required<LatencyPoint[]>();
  protected readonly table = signal(false);
  protected readonly hovered = signal<number | null>(null);
  protected readonly viewBox = `0 0 ${WIDTH} ${HEIGHT}`;
  protected readonly height = HEIGHT;
  protected readonly left = LEFT;
  protected readonly top = TOP;
  protected readonly bottom = BOTTOM;
  protected readonly plotRight = WIDTH - RIGHT;

  protected readonly newestFirst = computed(() => [...this.points()].reverse());

  private readonly scale = computed(() => {
    const points = this.points();
    const max = niceMax(Math.max(1, ...points.map((p) => p.p99)));
    const end = points.at(-1)?.ts ?? 0;
    return {
      max,
      x: (ts: number) => this.plotRight - ((end - ts) / 120_000) * (this.plotRight - LEFT),
      y: (value: number) => HEIGHT - BOTTOM - (value / max) * (HEIGHT - TOP - BOTTOM),
    };
  });

  protected readonly view = computed(() => {
    const { max, x, y } = this.scale();
    const points = this.points();
    const path = (key: 'p50' | 'p99'): string =>
      points.map((p, i) => `${i === 0 ? 'M' : 'L'}${x(p.ts).toFixed(1)},${y(p[key]).toFixed(1)}`).join('');
    const last = points.at(-1);
    let ends: { p50: number; p99: number } | null = null;
    if (last) {
      const p99 = y(last.p99);
      ends = { p99, p50: Math.max(y(last.p50), p99 + 14) }; // keeps the two labels apart
    }
    return {
      grid: [0, max / 2, max].map((value) => ({ value, y: y(value) })),
      p50: path('p50'),
      p99: path('p99'),
      ends,
    };
  });

  protected readonly hover = computed(() => {
    const at = this.hovered();
    const { x, y } = this.scale();
    if (at === null) return null;
    let nearest: LatencyPoint | undefined;
    for (const p of this.points()) {
      if (!nearest || Math.abs(x(p.ts) - at) < Math.abs(x(nearest.ts) - at)) nearest = p;
    }
    return nearest ? { point: nearest, x: x(nearest.ts), y50: y(nearest.p50), y99: y(nearest.p99) } : null;
  });

  protected onMove(event: PointerEvent): void {
    const box = (event.currentTarget as SVGElement).getBoundingClientRect();
    this.hovered.set(((event.clientX - box.left) / box.width) * WIDTH);
  }
}
