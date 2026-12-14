import dotenv from 'dotenv';
import path from 'node:path';

dotenv.config();

export interface AppConfig {
  nodeEnv: 'development' | 'test' | 'production';
  port: number;
  databasePath: string;
  ingestApiKey: string;
  corsOrigin: string;
  staleThresholdSeconds: number;
  simulatorEnabled: boolean;
  autoSeedOnEmpty: boolean;
}

const LOCAL_DEV_FALLBACK_KEY = 'local-dev-prototype-ingest-key-001';

export function loadConfig(env: NodeJS.ProcessEnv = process.env): AppConfig {
  const rawNodeEnv = env.NODE_ENV ?? 'development';
  const nodeEnv: AppConfig['nodeEnv'] =
    rawNodeEnv === 'production' || rawNodeEnv === 'test' ? rawNodeEnv : 'development';

  const port = Number(env.PORT ?? 4000);
  if (!Number.isInteger(port) || port < 1 || port > 65535) {
    throw new Error(`Invalid PORT configuration: ${env.PORT}`);
  }

  const staleThresholdSeconds = Number(env.STALE_THRESHOLD_SECONDS ?? 300);
  if (!Number.isInteger(staleThresholdSeconds) || staleThresholdSeconds < 10) {
    throw new Error(
      `Invalid STALE_THRESHOLD_SECONDS configuration: ${env.STALE_THRESHOLD_SECONDS}`,
    );
  }

  const configuredKey = env.INGEST_API_KEY?.trim();
  if (!configuredKey && nodeEnv === 'production') {
    throw new Error('INGEST_API_KEY must be set in production mode.');
  }

  const ingestApiKey = configuredKey || LOCAL_DEV_FALLBACK_KEY;
  if (!configuredKey && nodeEnv === 'development') {
    console.warn(
      '[VC-WEB-001] INGEST_API_KEY is not set in .env; using local-only prototype key for development.',
    );
  }

  const databasePath = env.DATABASE_PATH
    ? path.resolve(env.DATABASE_PATH)
    : path.resolve(process.cwd(), 'data/vaccine-carrier.db');

  const simulatorEnabled =
    env.SIMULATOR_ENABLED !== undefined
      ? env.SIMULATOR_ENABLED.toLowerCase() === 'true'
      : nodeEnv !== 'production';

  const autoSeedOnEmpty =
    env.AUTO_SEED_ON_EMPTY !== undefined
      ? env.AUTO_SEED_ON_EMPTY.toLowerCase() === 'true'
      : nodeEnv === 'development' && simulatorEnabled;

  return {
    nodeEnv,
    port,
    databasePath,
    ingestApiKey,
    corsOrigin: env.CORS_ORIGIN ?? 'http://localhost:5173',
    staleThresholdSeconds,
    simulatorEnabled,
    autoSeedOnEmpty,
  };
}
