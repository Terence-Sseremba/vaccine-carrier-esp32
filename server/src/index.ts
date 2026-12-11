import { createApp } from './app.js';
import { loadConfig } from './config.js';
import { TelemetryStore } from './db.js';

const config = loadConfig();
const store = new TelemetryStore(config.databasePath, config.staleThresholdSeconds);

if (config.autoSeedOnEmpty && store.countAllReadings() === 0) {
  const result = store.seedSimulatedFixtures();
  console.log(
    `[VC-WEB-001] Seeded ${result.inserted} simulated Milestone 1 fixture readings into empty database.`,
  );
}

const app = createApp({ store, config });

const server = app.listen(config.port, () => {
  console.log(`[VC-WEB-001] API listening on http://localhost:${config.port}`);
  console.log(`[VC-WEB-001] Database: ${config.databasePath}`);
  console.log(
    `[VC-WEB-001] Stale threshold: ${config.staleThresholdSeconds}s | Simulator: ${config.simulatorEnabled ? 'enabled' : 'disabled'}`,
  );
});

function shutdown(signal: string): void {
  console.log(`[VC-WEB-001] Received ${signal}; closing server and SQLite database.`);
  server.close(() => {
    store.close();
    process.exit(0);
  });
}

process.on('SIGINT', () => shutdown('SIGINT'));
process.on('SIGTERM', () => shutdown('SIGTERM'));
