import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { afterEach, describe, expect, it } from 'vitest';
import { TelemetryStore } from '../../backend/src/db.js';
import { buildScenarioPayload } from '../../shared/src/index.js';

describe('TelemetryStore SQLite persistence', () => {
  const tempDirs: string[] = [];

  afterEach(() => {
    for (const dir of tempDirs) {
      fs.rmSync(dir, { recursive: true, force: true });
    }
    tempDirs.length = 0;
  });

  it('persists readings across database close and reopen', () => {
    const tmpDir = fs.mkdtempSync(path.join(os.tmpdir(), 'vc-web-db-'));
    tempDirs.push(tmpDir);
    const dbPath = path.join(tmpDir, 'telemetry.db');

    const store1 = new TelemetryStore(dbPath, 300);
    const payload = buildScenarioPayload({
      scenario: 'normal',
      deviceId: 'VC-SIM-01',
      bootSessionId: 'BOOT-PERSIST',
      sequenceNumber: 1,
      deviceUptimeSeconds: 512,
    });
    const ingested = store1.ingestTelemetry(payload, '2026-12-11T09:00:00.000Z');
    expect(ingested.duplicate).toBe(false);
    expect(ingested.reading.device_uptime_seconds).toBe(512);
    expect(ingested.reading.received_at).toBe('2026-12-11T09:00:00.000Z');
    store1.close();

    // Reopen fresh instance against the same SQLite file
    const store2 = new TelemetryStore(dbPath, 300);
    const queried = store2.queryReadings({ deviceId: 'VC-SIM-01' });
    expect(queried.total).toBe(1);
    expect(queried.items[0].temperature_c).toBe(4.6);
    expect(queried.items[0].boot_session_id).toBe('BOOT-PERSIST');
    store2.close();
  });

  it('handles duplicate (device_id, boot_session_id, sequence_number) idempotently', () => {
    const store = new TelemetryStore(':memory:', 300);
    try {
      const payload = buildScenarioPayload({
        scenario: 'high',
        deviceId: 'VC-SIM-01',
        bootSessionId: 'BOOT-DUP',
        sequenceNumber: 77,
        deviceUptimeSeconds: 900,
      });

      const first = store.ingestTelemetry(payload, '2026-12-11T09:00:00.000Z');
      const second = store.ingestTelemetry(payload, '2026-12-11T09:00:05.000Z');

      expect(first.duplicate).toBe(false);
      expect(first.generated_events.length).toBe(1);
      expect(second.duplicate).toBe(true);
      expect(second.reading.id).toBe(first.reading.id);
      expect(second.generated_events.length).toBe(0);

      expect(store.queryReadings({ deviceId: 'VC-SIM-01' }).total).toBe(1);
      expect(store.queryEvents({ deviceId: 'VC-SIM-01' }).total).toBe(1);
    } finally {
      store.close();
    }
  });

  it('generates transition events and supports state, validity, session, and sort filters', () => {
    const store = new TelemetryStore(':memory:', 300);
    try {
      const t0 = Date.parse('2026-12-11T09:00:00.000Z');
      const sequence = ['normal', 'low', 'high', 'invalid', 'recovery'] as const;

      sequence.forEach((scenario, idx) => {
        store.ingestTelemetry(
          buildScenarioPayload({
            scenario,
            deviceId: 'VC-SIM-01',
            bootSessionId: 'BOOT-FLOW',
            sequenceNumber: idx + 1,
            deviceUptimeSeconds: (idx + 1) * 60,
          }),
          new Date(t0 + idx * 60_000).toISOString(),
        );
      });

      const invalidOnly = store.queryReadings({
        deviceId: 'VC-SIM-01',
        sensorValid: false,
      });
      expect(invalidOnly.total).toBe(1);
      expect(invalidOnly.items[0].reading_state).toBe('invalid_sensor');
      expect(invalidOnly.items[0].temperature_c).toBeNull();
      expect(invalidOnly.items[0].raw_temperature_c).toBe(99.9);

      const alertsOnly = store.queryReadings({
        deviceId: 'VC-SIM-01',
        states: ['low_alert', 'high_alert'],
        sort: 'oldest',
      });
      expect(alertsOnly.total).toBe(2);
      expect(alertsOnly.items[0].reading_state).toBe('low_alert');
      expect(alertsOnly.items[1].reading_state).toBe('high_alert');

      const events = store.queryEvents({ deviceId: 'VC-SIM-01', sort: 'oldest' });
      expect(events.items.map((e) => e.event_type)).toEqual([
        'alert_low',
        'alert_high',
        'sensor_fault',
        'recovery',
      ]);
    } finally {
      store.close();
    }
  });

  it('ages simulated device into stale state and logs stale_detected event', () => {
    const store = new TelemetryStore(':memory:', 300);
    try {
      const nowMs = Date.parse('2026-12-11T09:30:00.000Z');
      store.ingestTelemetry(
        buildScenarioPayload({
          scenario: 'normal',
          deviceId: 'VC-SIM-01',
          bootSessionId: 'BOOT-STALE',
          sequenceNumber: 1,
          deviceUptimeSeconds: 300,
        }),
        new Date(nowMs - 10_000).toISOString(),
      );

      const before = store.getDeviceStatus('VC-SIM-01', nowMs);
      expect(before?.operational_state).toBe('normal');

      const staleResult = store.simulateStaleDevice('VC-SIM-01', 18, nowMs);
      expect(staleResult).not.toBeNull();
      expect(staleResult?.status.operational_state).toBe('stale');
      expect(staleResult?.status.is_stale).toBe(true);
      expect(staleResult?.event.event_type).toBe('stale_detected');
    } finally {
      store.close();
    }
  });
});
