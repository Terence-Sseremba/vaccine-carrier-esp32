import { loadConfig } from '../backend/src/config.js';
import { TelemetryStore } from '../backend/src/db.js';

const config = loadConfig();
const store = new TelemetryStore(config.databasePath, config.staleThresholdSeconds);

try {
  const result = store.seedSimulatedFixtures();
  console.log(
    `Seeded simulated fixtures into ${config.databasePath}: ${result.inserted} inserted, ${result.duplicates} already present.`,
  );
} finally {
  store.close();
}
