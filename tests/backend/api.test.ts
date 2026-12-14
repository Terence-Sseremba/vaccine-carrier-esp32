import request from 'supertest';
import { afterEach, beforeEach, describe, expect, it } from 'vitest';
import { createApp } from '../../backend/src/app.js';
import type { AppConfig } from '../../backend/src/config.js';
import { TelemetryStore } from '../../backend/src/db.js';
import { buildScenarioPayload } from '../../shared/src/index.js';

const TEST_API_KEY = 'test-suite-ingest-key-vc-web-001';

describe('VC-WEB-001 HTTP API Integration', () => {
  let store: TelemetryStore;
  let fixedNowMs: number;
  let app: ReturnType<typeof createApp>;

  beforeEach(() => {
    fixedNowMs = Date.parse('2026-12-11T09:24:12.000Z');
    store = new TelemetryStore(':memory:', 300);
    const config: AppConfig = {
      nodeEnv: 'test',
      port: 0,
      databasePath: ':memory:',
      ingestApiKey: TEST_API_KEY,
      corsOrigin: '*',
      staleThresholdSeconds: 300,
      simulatorEnabled: true,
      autoSeedOnEmpty: false,
    };
    app = createApp({ store, config, now: () => fixedNowMs });
  });

  afterEach(() => {
    store.close();
  });

  it('returns health check metadata with contract version and disclaimer', async () => {
    const res = await request(app).get('/api/v1/health');
    expect(res.status).toBe(200);
    expect(res.body.status).toBe('ok');
    expect(res.body.contract_version).toBe('1.0.0');
    expect(res.body.nominal_range_c).toEqual({ min: 2, max: 8 });
    expect(res.body.disclaimer).toContain('Not a Certified Medical Device');
  });

  it('rejects unauthorized ingestion requests with 401', async () => {
    const payload = buildScenarioPayload({
      scenario: 'normal',
      deviceId: 'VC-SIM-01',
      bootSessionId: 'BOOT-AUTH',
      sequenceNumber: 1,
      deviceUptimeSeconds: 100,
    });

    const missingKey = await request(app).post('/api/v1/telemetry').send(payload);
    expect(missingKey.status).toBe(401);
    expect(missingKey.body.error).toBe('unauthorized');

    const wrongKey = await request(app)
      .post('/api/v1/telemetry')
      .set('X-API-Key', 'wrong-key')
      .send(payload);
    expect(wrongKey.status).toBe(401);
  });

  it('rejects malformed payloads and invalid JSON with 400', async () => {
    const malformed = await request(app)
      .post('/api/v1/telemetry')
      .set('Authorization', `Bearer ${TEST_API_KEY}`)
      .send({
        device_id: 'VC-SIM-01',
        temperature_c: 4.5,
      });

    expect(malformed.status).toBe(400);
    expect(malformed.body.error).toBe('validation_error');
    expect(Array.isArray(malformed.body.details)).toBe(true);

    const invalidJson = await request(app)
      .post('/api/v1/telemetry')
      .set('X-API-Key', TEST_API_KEY)
      .set('Content-Type', 'application/json')
      .send('{ bad json');

    expect(invalidJson.status).toBe(400);
    expect(invalidJson.body.error).toBe('invalid_json');
  });

  it('accepts valid authenticated telemetry, deduplicates retries, and exposes filtered history', async () => {
    const normalPayload = buildScenarioPayload({
      scenario: 'normal',
      deviceId: 'VC-SIM-01',
      bootSessionId: 'BOOT-89A4',
      sequenceNumber: 10,
      deviceUptimeSeconds: 3600,
    });

    const created = await request(app)
      .post('/api/v1/telemetry')
      .set('Authorization', `Bearer ${TEST_API_KEY}`)
      .send(normalPayload);

    expect(created.status).toBe(201);
    expect(created.body.duplicate).toBe(false);
    expect(created.body.reading.reading_state).toBe('normal');
    expect(created.body.reading.is_simulated).toBe(true);
    expect(created.body.reading.received_at).toBe('2026-12-11T09:24:12.000Z');
    expect(created.body.reading.device_uptime_seconds).toBe(3600);

    // Retry same sequence -> idempotent 200 duplicate
    const dup = await request(app)
      .post('/api/v1/telemetry')
      .set('X-API-Key', TEST_API_KEY)
      .send(normalPayload);
    expect(dup.status).toBe(200);
    expect(dup.body.duplicate).toBe(true);

    // Advance server time by 60s and send invalid sensor fault
    fixedNowMs += 60_000;
    const faultPayload = buildScenarioPayload({
      scenario: 'invalid',
      deviceId: 'VC-SIM-01',
      bootSessionId: 'BOOT-89A4',
      sequenceNumber: 11,
      deviceUptimeSeconds: 3660,
    });
    const faultRes = await request(app)
      .post('/api/v1/telemetry')
      .set('X-API-Key', TEST_API_KEY)
      .send(faultPayload);
    expect(faultRes.status).toBe(201);
    expect(faultRes.body.reading.reading_state).toBe('invalid_sensor');
    expect(faultRes.body.generated_events[0].event_type).toBe('sensor_fault');

    // Verify status reflects invalid_sensor
    const statusRes = await request(app).get('/api/v1/devices/VC-SIM-01/status');
    expect(statusRes.status).toBe(200);
    expect(statusRes.body.operational_state).toBe('invalid_sensor');

    // Verify readings filter
    const filtered = await request(app).get(
      '/api/v1/readings?device_id=VC-SIM-01&state=invalid_sensor&sensor_valid=false',
    );
    expect(filtered.status).toBe(200);
    expect(filtered.body.total).toBe(1);
    expect(filtered.body.items[0].sequence_number).toBe(11);

    // Advance clock past stale threshold (6 minutes) and confirm stale override
    fixedNowMs += 6 * 60 * 1000;
    const staleStatus = await request(app).get('/api/v1/devices/VC-SIM-01/status');
    expect(staleStatus.status).toBe(200);
    expect(staleStatus.body.operational_state).toBe('stale');
    expect(staleStatus.body.is_stale).toBe(true);
  });

  it('supports authenticated simulator seed, stale, and reset endpoints', async () => {
    const seedRes = await request(app)
      .post('/api/v1/simulator/seed')
      .set('X-API-Key', TEST_API_KEY);
    expect(seedRes.status).toBe(201);
    expect(seedRes.body.inserted).toBeGreaterThan(10);

    const staleRes = await request(app)
      .post('/api/v1/simulator/stale')
      .set('X-API-Key', TEST_API_KEY)
      .send({ device_id: 'VC-SIM-01', minutes_ago: 18 });
    expect(staleRes.status).toBe(200);
    expect(staleRes.body.device.operational_state).toBe('stale');

    const resetRes = await request(app)
      .post('/api/v1/simulator/reset')
      .set('X-API-Key', TEST_API_KEY)
      .send({});
    expect(resetRes.status).toBe(200);
    expect(resetRes.body.deleted_readings).toBeGreaterThan(10);
  });
});
