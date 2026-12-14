import { describe, expect, it } from 'vitest';
import {
  buildScenarioPayload,
  evaluateOperationalState,
  evaluateReadingState,
  formatUptimeSeconds,
  telemetryIngestSchema,
} from '../../shared/src/index.js';

describe('evaluateReadingState', () => {
  it('classifies nominal 2.0–8.0 °C boundaries inclusively as normal', () => {
    expect(evaluateReadingState(true, 2.0)).toBe('normal');
    expect(evaluateReadingState(true, 4.6)).toBe('normal');
    expect(evaluateReadingState(true, 8.0)).toBe('normal');
  });

  it('classifies below 2.0 °C as low_alert and above 8.0 °C as high_alert', () => {
    expect(evaluateReadingState(true, 1.99)).toBe('low_alert');
    expect(evaluateReadingState(true, -0.5)).toBe('low_alert');
    expect(evaluateReadingState(true, 8.01)).toBe('high_alert');
    expect(evaluateReadingState(true, 11.4)).toBe('high_alert');
  });

  it('classifies sensor_valid=false or null temperature as invalid_sensor', () => {
    expect(evaluateReadingState(false, 4.6)).toBe('invalid_sensor');
    expect(evaluateReadingState(false, null)).toBe('invalid_sensor');
    expect(evaluateReadingState(true, null)).toBe('invalid_sensor');
  });
});

describe('evaluateOperationalState (stale safety rule)', () => {
  const baseTime = Date.parse('2026-12-11T09:24:12.000Z');

  it('keeps normal state when packet receipt is within stale threshold', () => {
    const res = evaluateOperationalState({
      latestReadingState: 'normal',
      lastReceivedAtIso: '2026-12-11T09:20:00.000Z',
      nowMs: baseTime,
      staleThresholdSeconds: 300,
    });
    expect(res.operationalState).toBe('normal');
    expect(res.isStale).toBe(false);
    expect(res.ageSeconds).toBe(252);
  });

  it('overrides a normal reading to stale when receipt age exceeds threshold', () => {
    const res = evaluateOperationalState({
      latestReadingState: 'normal',
      lastReceivedAtIso: '2026-12-11T09:06:12.000Z', // 18 minutes earlier
      nowMs: baseTime,
      staleThresholdSeconds: 300,
    });
    expect(res.operationalState).toBe('stale');
    expect(res.isStale).toBe(true);
    expect(res.ageSeconds).toBe(1080);
  });

  it('returns no_data when no reading exists yet', () => {
    const res = evaluateOperationalState({
      latestReadingState: null,
      lastReceivedAtIso: null,
      nowMs: baseTime,
    });
    expect(res.operationalState).toBe('no_data');
    expect(res.isStale).toBe(false);
    expect(res.ageSeconds).toBeNull();
  });
});

describe('telemetryIngestSchema validation', () => {
  it('accepts all valid scenario fixtures', () => {
    const scenarios = ['normal', 'low', 'high', 'invalid', 'recovery'] as const;
    for (const [idx, scenario] of scenarios.entries()) {
      const payload = buildScenarioPayload({
        scenario,
        deviceId: 'VC-SIM-01',
        bootSessionId: 'BOOT-TEST-1',
        sequenceNumber: idx + 1,
        deviceUptimeSeconds: 100 + idx * 60,
      });
      const parsed = telemetryIngestSchema.safeParse(payload);
      expect(parsed.success, `Expected scenario '${scenario}' to pass`).toBe(true);
    }
  });

  it('rejects missing boot_session_id or negative uptime', () => {
    const parsed = telemetryIngestSchema.safeParse({
      device_id: 'VC-SIM-01',
      sequence_number: 1,
      device_uptime_seconds: -5,
      sensor_valid: true,
      temperature_c: 4.5,
      event_type: 'periodic_reading',
    });
    expect(parsed.success).toBe(false);
  });

  it('rejects sensor_valid=true with null temperature_c', () => {
    const parsed = telemetryIngestSchema.safeParse({
      device_id: 'VC-SIM-01',
      boot_session_id: 'BOOT-01',
      sequence_number: 1,
      device_uptime_seconds: 120,
      sensor_valid: true,
      temperature_c: null,
      event_type: 'periodic_reading',
      data_source: 'simulated',
    });
    expect(parsed.success).toBe(false);
  });

  it('rejects invented client measurement timestamp fields (strict contract)', () => {
    const parsed = telemetryIngestSchema.safeParse({
      device_id: 'VC-SIM-01',
      boot_session_id: 'BOOT-01',
      sequence_number: 2,
      device_uptime_seconds: 180,
      sensor_valid: true,
      temperature_c: 4.5,
      event_type: 'periodic_reading',
      data_source: 'simulated',
      measured_at: '2026-12-11T09:00:00.000Z',
    });
    expect(parsed.success).toBe(false);
  });
});

describe('formatUptimeSeconds', () => {
  it('formats uptime consistently as HHh MMm SSs', () => {
    expect(formatUptimeSeconds(8075)).toBe('02h 14m 35s');
    expect(formatUptimeSeconds(0)).toBe('00h 00m 00s');
  });
});
