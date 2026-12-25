// Screenshots for proof/. Selected with --grep by scripts/capture-proof.sh.
import { expect, test } from '@playwright/test';

const dir = process.env.SHOTS_DIR ?? '/tmp/shots';
const grafana = process.env.GRAFANA_URL ?? 'http://grafana:3000';

test('console', async ({ page }) => {
  await page.goto('/');
  await expect(page.getByTestId('fix-state')).toContainText('Active');
  await page.waitForTimeout(Number(process.env.CHART_SECONDS ?? 30) * 1_000);
  await page.screenshot({ path: `${dir}/01-${process.env.CONSOLE_NAME ?? 'console-live'}.png` });
});

test('grafana', async ({ page }) => {
  await page.goto(`${grafana}/d/gateway/exchange-gateway?kiosk&from=now-10m&to=now`);
  await expect(page.getByText('Tick-to-order latency')).toBeVisible();
  await page.waitForTimeout(6_000);
  await page.screenshot({ path: `${dir}/02-${process.env.GRAFANA_NAME ?? 'grafana-latency'}.png` });
});

test('drill', async ({ page }) => {
  await page.goto('/');
  await expect(page.getByTestId('session-log')).toContainText('fix gap filled');
  await page.waitForTimeout(3_000);
  await page.screenshot({ path: `${dir}/03-drill-recovery.png` });
  await expect(page.getByTestId('differences')).toHaveText('0');
  await page.getByTestId('reconciliation').screenshot({ path: `${dir}/04-reconciliation.png` });
});
