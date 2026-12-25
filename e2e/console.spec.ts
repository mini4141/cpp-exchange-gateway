import { expect, test } from '@playwright/test';

test('a new fill appears without a reload', async ({ page }) => {
  await page.goto('/');
  await expect(page.getByTestId('fix-state')).toContainText('Active');
  await expect(page.getByTestId('book').locator('tbody tr')).toHaveCount(5);
  const newest = page.getByTestId('fills').locator('tbody tr').first();
  const before = await newest.innerText();
  await expect(newest).not.toHaveText(before, { timeout: 30_000 });
});

test('the kill switch stops new orders within one second', async ({ page, request }) => {
  const newestOrder = async (): Promise<string> => (await (await request.get('/api/orders')).json())[0].clOrdId;
  await page.goto('/');
  await expect(page.getByTestId('trading-state')).toHaveText('Trading');
  try {
    await page.getByTestId('kill-switch').click();
    await expect(page.getByTestId('trading-state')).toHaveText('New orders stopped');
    await page.waitForTimeout(1_000);
    const last = await newestOrder();
    await page.waitForTimeout(3_000);
    expect(await newestOrder()).toBe(last);
    await expect(page.getByTestId('open-orders')).toHaveText('0');
  } finally {
    await request.post('/api/kill-switch', { data: { on: false } });
  }
  await expect(page.getByTestId('trading-state')).toHaveText('Trading');
});
