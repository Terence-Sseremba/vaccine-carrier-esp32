import fs from 'node:fs';
import path from 'node:path';
import cors from 'cors';
import express, { type NextFunction, type Request, type Response } from 'express';
import helmet from 'helmet';
import { z } from 'zod';
import {
  API_CONTRACT_VERSION,
  DATA_SOURCES,
  EVENT_SEVERITIES,
  NOMINAL_TEMP_MAX_C,
  NOMINAL_TEMP_MIN_C,
  PROTOTYPE_DISCLAIMER,
  READING_STATES,
  SYSTEM_EVENT_TYPES,
  telemetryIngestSchema,
  type DataSource,
  type EventSeverity,
  type ReadingState,
  type SystemEventType,
} from '../../shared/src/index.js';
import type { AppConfig } from './config.js';
import type { TelemetryStore } from './db.js';
import { createIngestAuthMiddleware } from './middleware/auth.js';

export interface CreateAppOptions {
  store: TelemetryStore;
  config: AppConfig;
  now?: () => number;
}

const staleTriggerSchema = z
  .object({
    device_id: z.string().trim().min(3).max(64),
    minutes_ago: z.number().int().min(6).max(1440).default(18),
  })
  .strict();

const resetTriggerSchema = z
  .object({
    device_id: z.string().trim().min(3).max(64).optional(),
  })
  .strict();

function parsePositiveInt(raw: unknown, fallback: number, max: number): number {
  if (raw === undefined || raw === null || raw === '') return fallback;
  const parsed = Number(raw);
  if (!Number.isInteger(parsed) || parsed < 0) return fallback;
  return Math.min(max, parsed);
}

export function createApp({ store, config, now = () => Date.now() }: CreateAppOptions) {
  const app = express();
  const requireIngestAuth = createIngestAuthMiddleware(config.ingestApiKey);

  app.disable('x-powered-by');
  app.use(
    helmet({
      contentSecurityPolicy: false,
    }),
  );
  app.use(
    cors({
      origin: config.corsOrigin === '*' ? true : config.corsOrigin.split(',').map((o) => o.trim()),
      credentials: false,
    }),
  );
  app.use(express.json({ limit: '64kb' }));

  // Handle invalid JSON syntax cleanly
  app.use((err: unknown, _req: Request, res: Response, next: NextFunction) => {
    if (
      err instanceof SyntaxError &&
      'status' in err &&
      (err as { status?: number }).status === 400
    ) {
      res.status(400).json({
        error: 'invalid_json',
        message: 'Request body must be valid JSON.',
      });
      return;
    }
    next(err);
  });

  // 1. Health endpoint
  app.get('/api/v1/health', (_req: Request, res: Response) => {
    const dbConnected = store.ping();
    res.status(dbConnected ? 200 : 503).json({
      status: dbConnected ? 'ok' : 'degraded',
      contract_version: API_CONTRACT_VERSION,
      server_time: new Date(now()).toISOString(),
      database: dbConnected ? 'connected' : 'unavailable',
      stale_threshold_seconds: config.staleThresholdSeconds,
      nominal_range_c: {
        min: NOMINAL_TEMP_MIN_C,
        max: NOMINAL_TEMP_MAX_C,
      },
      simulator_enabled: config.simulatorEnabled,
      disclaimer: PROTOTYPE_DISCLAIMER,
    });
  });

  // 2. Authenticated telemetry ingestion endpoint
  app.post('/api/v1/telemetry', requireIngestAuth, (req: Request, res: Response) => {
    const parsed = telemetryIngestSchema.safeParse(req.body);
    if (!parsed.success) {
      res.status(400).json({
        error: 'validation_error',
        message: 'Telemetry payload failed contract validation.',
        details: parsed.error.issues.map((issue) => ({
          path: issue.path.length > 0 ? issue.path.join('.') : 'body',
          message: issue.message,
        })),
      });
      return;
    }

    const receivedAtIso = new Date(now()).toISOString();
    const result = store.ingestTelemetry(parsed.data, receivedAtIso);
    res.status(result.duplicate ? 200 : 201).json(result);
  });

  // 3. Devices summary with live freshness evaluation
  app.get('/api/v1/devices', (_req: Request, res: Response) => {
    const currentNow = now();
    const devices = store.listDevices(currentNow);
    res.json({
      items: devices,
      total: devices.length,
      server_time: new Date(currentNow).toISOString(),
      contract_version: API_CONTRACT_VERSION,
    });
  });

  // 4. Single device live status
  app.get('/api/v1/devices/:deviceId/status', (req: Request, res: Response) => {
    const deviceId = String(req.params.deviceId ?? '');
    const status = store.getDeviceStatus(deviceId, now());
    if (!status) {
      res.status(404).json({
        error: 'device_not_found',
        message: `No telemetry records found for device '${deviceId}'.`,
      });
      return;
    }
    res.json(status);
  });

  // 5. Persistent readings history with filtering and sorting
  app.get('/api/v1/readings', (req: Request, res: Response) => {
    const deviceId =
      typeof req.query.device_id === 'string' && req.query.device_id.trim()
        ? req.query.device_id.trim()
        : undefined;

    let states: ReadingState[] | undefined;
    if (typeof req.query.state === 'string' && req.query.state.trim()) {
      const requested = req.query.state
        .split(',')
        .map((s) => s.trim())
        .filter(Boolean);
      const invalid = requested.filter((s) => !(READING_STATES as readonly string[]).includes(s));
      if (invalid.length > 0) {
        res.status(400).json({
          error: 'invalid_query',
          message: `Invalid state filter: ${invalid.join(', ')}. Allowed: ${READING_STATES.join(', ')}`,
        });
        return;
      }
      states = requested as ReadingState[];
    }

    let sensorValid: boolean | undefined;
    if (req.query.sensor_valid === 'true') sensorValid = true;
    else if (req.query.sensor_valid === 'false') sensorValid = false;
    else if (req.query.sensor_valid !== undefined && req.query.sensor_valid !== '') {
      res.status(400).json({
        error: 'invalid_query',
        message: 'sensor_valid must be "true" or "false".',
      });
      return;
    }

    const bootSessionId =
      typeof req.query.boot_session_id === 'string' && req.query.boot_session_id.trim()
        ? req.query.boot_session_id.trim()
        : undefined;

    let dataSource: DataSource | undefined;
    if (typeof req.query.data_source === 'string' && req.query.data_source.trim()) {
      const rawSource = req.query.data_source.trim();
      if (!(DATA_SOURCES as readonly string[]).includes(rawSource)) {
        res.status(400).json({
          error: 'invalid_query',
          message: `Invalid data_source filter: ${rawSource}.`,
        });
        return;
      }
      dataSource = rawSource as DataSource;
    }

    const from =
      typeof req.query.from === 'string' && req.query.from.trim()
        ? req.query.from.trim()
        : undefined;
    const to =
      typeof req.query.to === 'string' && req.query.to.trim() ? req.query.to.trim() : undefined;

    const sort = req.query.sort === 'oldest' ? 'oldest' : 'newest';
    const limit = parsePositiveInt(req.query.limit, 50, 500);
    const offset = parsePositiveInt(req.query.offset, 0, 100_000);

    const { items, total } = store.queryReadings({
      deviceId,
      states,
      sensorValid,
      bootSessionId,
      dataSource,
      from,
      to,
      sort,
      limit,
      offset,
    });

    res.json({
      items,
      total,
      limit,
      offset,
      server_time: new Date(now()).toISOString(),
    });
  });

  // 6. Persistent events log with filtering and sorting
  app.get('/api/v1/events', (req: Request, res: Response) => {
    const deviceId =
      typeof req.query.device_id === 'string' && req.query.device_id.trim()
        ? req.query.device_id.trim()
        : undefined;

    let eventTypes: SystemEventType[] | undefined;
    if (typeof req.query.event_type === 'string' && req.query.event_type.trim()) {
      const requested = req.query.event_type
        .split(',')
        .map((s) => s.trim())
        .filter(Boolean);
      const invalid = requested.filter(
        (s) => !(SYSTEM_EVENT_TYPES as readonly string[]).includes(s),
      );
      if (invalid.length > 0) {
        res.status(400).json({
          error: 'invalid_query',
          message: `Invalid event_type filter: ${invalid.join(', ')}.`,
        });
        return;
      }
      eventTypes = requested as SystemEventType[];
    }

    let severity: EventSeverity | undefined;
    if (typeof req.query.severity === 'string' && req.query.severity.trim()) {
      const rawSeverity = req.query.severity.trim();
      if (!(EVENT_SEVERITIES as readonly string[]).includes(rawSeverity)) {
        res.status(400).json({
          error: 'invalid_query',
          message: `Invalid severity filter: ${rawSeverity}.`,
        });
        return;
      }
      severity = rawSeverity as EventSeverity;
    }

    const bootSessionId =
      typeof req.query.boot_session_id === 'string' && req.query.boot_session_id.trim()
        ? req.query.boot_session_id.trim()
        : undefined;

    const sort = req.query.sort === 'oldest' ? 'oldest' : 'newest';
    const limit = parsePositiveInt(req.query.limit, 50, 500);
    const offset = parsePositiveInt(req.query.offset, 0, 100_000);

    const { items, total } = store.queryEvents({
      deviceId,
      eventTypes,
      severity,
      bootSessionId,
      sort,
      limit,
      offset,
    });

    res.json({
      items,
      total,
      limit,
      offset,
      server_time: new Date(now()).toISOString(),
    });
  });

  // 7. Milestone 1 Simulator helper endpoints (authenticated & feature-gated)
  app.post('/api/v1/simulator/stale', requireIngestAuth, (req: Request, res: Response) => {
    if (!config.simulatorEnabled) {
      res.status(403).json({
        error: 'simulator_disabled',
        message: 'Simulator endpoints are disabled in this environment.',
      });
      return;
    }

    const parsed = staleTriggerSchema.safeParse(req.body);
    if (!parsed.success) {
      res.status(400).json({
        error: 'validation_error',
        message: 'Invalid stale simulation request.',
        details: parsed.error.issues.map((issue) => ({
          path: issue.path.join('.') || 'body',
          message: issue.message,
        })),
      });
      return;
    }

    const result = store.simulateStaleDevice(parsed.data.device_id, parsed.data.minutes_ago, now());

    if (!result) {
      res.status(404).json({
        error: 'simulated_device_not_found',
        message: `No simulated readings found for device '${parsed.data.device_id}'.`,
      });
      return;
    }

    res.status(200).json({
      status: 'stale_simulated',
      device: result.status,
      event: result.event,
    });
  });

  app.post('/api/v1/simulator/seed', requireIngestAuth, (_req: Request, res: Response) => {
    if (!config.simulatorEnabled) {
      res.status(403).json({
        error: 'simulator_disabled',
        message: 'Simulator endpoints are disabled in this environment.',
      });
      return;
    }

    const seeded = store.seedSimulatedFixtures(now());
    res.status(201).json({
      status: 'seeded',
      ...seeded,
      server_time: new Date(now()).toISOString(),
    });
  });

  app.post('/api/v1/simulator/reset', requireIngestAuth, (req: Request, res: Response) => {
    if (!config.simulatorEnabled) {
      res.status(403).json({
        error: 'simulator_disabled',
        message: 'Simulator endpoints are disabled in this environment.',
      });
      return;
    }

    const parsed = resetTriggerSchema.safeParse(req.body ?? {});
    if (!parsed.success) {
      res.status(400).json({
        error: 'validation_error',
        message: 'Invalid simulator reset request.',
      });
      return;
    }

    const result = store.resetSimulatedData(parsed.data.device_id);
    res.status(200).json({
      status: 'reset',
      deleted_readings: result.deletedReadings,
      deleted_events: result.deletedEvents,
    });
  });

  // Serve built frontend bundle in production/combined builds when present
  const frontendDistDir = path.resolve(process.cwd(), 'frontend/dist');
  if (fs.existsSync(frontendDistDir)) {
    app.use(express.static(frontendDistDir));
    app.get('*', (req: Request, res: Response, next: NextFunction) => {
      if (req.path.startsWith('/api/')) {
        next();
        return;
      }
      res.sendFile(path.join(frontendDistDir, 'index.html'));
    });
  }

  // 404 fallback for API routes
  app.use('/api', (_req: Request, res: Response) => {
    res.status(404).json({
      error: 'not_found',
      message: 'API endpoint not found.',
    });
  });

  // Generic error handler
  app.use((err: unknown, _req: Request, res: Response, _next: NextFunction) => {
    console.error('[VC-WEB-001] Unhandled server error:', err);
    res.status(500).json({
      error: 'internal_server_error',
      message: 'An unexpected server error occurred.',
    });
  });

  return app;
}
