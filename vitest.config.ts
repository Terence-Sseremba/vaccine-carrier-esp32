import { defineConfig } from 'vitest/config';
import react from '@vitejs/plugin-react';

export default defineConfig({
  plugins: [react()],
  test: {
    globals: true,
    include: ['tests/**/*.test.{ts,tsx}'],
    environmentMatchGlobs: [
      ['tests/frontend/**', 'jsdom'],
      ['tests/backend/**', 'node'],
    ],
    setupFiles: ['./tests/setup.ts'],
  },
});
