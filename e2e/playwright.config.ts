import { defineConfig } from '@playwright/test';

const out = process.env.OUT_DIR ?? '/tmp/e2e';

export default defineConfig({
  testDir: '.',
  testMatch: /.*\.(spec|capture)\.ts/,
  timeout: 60_000,
  workers: 1,
  outputDir: '/tmp/test-results',
  reporter: [['list'], ['junit', { outputFile: `${out}/${process.env.REPORT ?? 'playwright'}.xml` }]],
  use: {
    baseURL: process.env.BASE_URL ?? 'http://console:8080',
    viewport: { width: 1440, height: 1000 },
    colorScheme: 'dark',
    timezoneId: 'UTC',
  },
});
