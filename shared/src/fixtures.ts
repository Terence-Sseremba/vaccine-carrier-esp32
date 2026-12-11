import type { TelemetryIngestPayload } from './contract.js';

export type SimulatorScenarioKey = 'normal' | 'low' | 'high' | 'invalid' | 'recovery' | 'stale';

export interface SeedFixtureEntry {
  minutesAgo: number;
  payload: TelemetryIngestPayload;
}

export const DEFAULT_SIMULATED_DEVICES = [
  {
    device_id: 'VC-SIM-01',
    display_name: 'VC-SIM-01 (WHO PQS-E004)',
    boot_session_id: 'BOOT-89A4',
  },
  {
    device_id: 'VC-SIM-02',
    display_name: 'VC-SIM-02 (Field Unit B)',
    boot_session_id: 'BOOT-42C1',
  },
] as const;

/**
 * Deterministic Milestone 1 simulated dataset covering:
 * - Normal operation (2–8 °C)
 * - Low alert (< 2 °C)
 * - High alert (> 8 °C)
 * - Stale gap (14-minute disconnect gap in trend history)
 * - Invalid sensor fault (raw 99.9 °C suppressed)
 * - Recovery back into 2–8 °C safe range
 */
export function getSeedFixtures(): SeedFixtureEntry[] {
  return [
    // VC-SIM-01 — 90-minute simulated timeline with excursions, stale gap, fault & recovery
    {
      minutesAgo: 90,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 401,
        device_uptime_seconds: 2675,
        sensor_valid: true,
        temperature_c: 4.7,
        event_type: 'periodic_reading',
        data_source: 'simulated',
        notes: 'Simulated baseline reading within nominal 2–8 °C range',
      },
    },
    {
      minutesAgo: 84,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 402,
        device_uptime_seconds: 3035,
        sensor_valid: true,
        temperature_c: 5.0,
        event_type: 'periodic_reading',
        data_source: 'simulated',
      },
    },
    {
      minutesAgo: 78,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 403,
        device_uptime_seconds: 3395,
        sensor_valid: true,
        temperature_c: 1.8,
        event_type: 'alert_low',
        data_source: 'simulated',
        notes: 'Simulated cold excursion below 2.0 °C threshold',
      },
    },
    {
      minutesAgo: 74,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 404,
        device_uptime_seconds: 3635,
        sensor_valid: true,
        temperature_c: 1.4,
        event_type: 'alert_low',
        data_source: 'simulated',
        notes: 'Simulated freeze risk persists',
      },
    },
    {
      minutesAgo: 68,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 405,
        device_uptime_seconds: 3995,
        sensor_valid: true,
        temperature_c: 3.6,
        event_type: 'recovery',
        data_source: 'simulated',
        notes: 'Simulated recovery back inside 2–8 °C nominal range',
      },
    },
    {
      minutesAgo: 60,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 407,
        device_uptime_seconds: 4475,
        sensor_valid: true,
        temperature_c: 5.6,
        event_type: 'periodic_reading',
        data_source: 'simulated',
      },
    },
    {
      minutesAgo: 52,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 409,
        device_uptime_seconds: 4955,
        sensor_valid: true,
        temperature_c: 9.2,
        event_type: 'alert_high',
        data_source: 'simulated',
        notes: 'Simulated heat excursion above 8.0 °C threshold',
      },
    },
    {
      minutesAgo: 44,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 411,
        device_uptime_seconds: 5435,
        sensor_valid: true,
        temperature_c: 6.0,
        event_type: 'recovery',
        data_source: 'simulated',
        notes: 'Simulated thermal recovery after lid seal check',
      },
    },
    // 14-minute simulated connectivity / stale gap between 44m ago and 30m ago
    {
      minutesAgo: 30,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 413,
        device_uptime_seconds: 6275,
        sensor_valid: true,
        temperature_c: 5.2,
        event_type: 'periodic_reading',
        data_source: 'simulated',
        notes: 'Simulated packet received after 14m connectivity gap',
      },
    },
    {
      minutesAgo: 20,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 414,
        device_uptime_seconds: 6875,
        sensor_valid: false,
        temperature_c: null,
        raw_temperature_c: 99.9,
        event_type: 'sensor_fault',
        data_source: 'simulated',
        notes: 'Simulated sensor fault (raw sentinel 99.9 °C suppressed)',
      },
    },
    {
      minutesAgo: 14,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 415,
        device_uptime_seconds: 7235,
        sensor_valid: true,
        temperature_c: 4.9,
        event_type: 'recovery',
        data_source: 'simulated',
        notes: 'Simulated sensor probe recovered and valid',
      },
    },
    {
      minutesAgo: 9,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 416,
        device_uptime_seconds: 7535,
        sensor_valid: true,
        temperature_c: 4.5,
        event_type: 'periodic_reading',
        data_source: 'simulated',
      },
    },
    {
      minutesAgo: 5,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 417,
        device_uptime_seconds: 7775,
        sensor_valid: true,
        temperature_c: 4.8,
        event_type: 'periodic_reading',
        data_source: 'simulated',
      },
    },
    {
      minutesAgo: 0.2,
      payload: {
        device_id: 'VC-SIM-01',
        boot_session_id: 'BOOT-89A4',
        sequence_number: 418,
        device_uptime_seconds: 8075,
        sensor_valid: true,
        temperature_c: 4.6,
        event_type: 'periodic_reading',
        data_source: 'simulated',
      },
    },

    // VC-SIM-02 — Second simulated carrier unit (currently in fresh normal state)
    {
      minutesAgo: 25,
      payload: {
        device_id: 'VC-SIM-02',
        boot_session_id: 'BOOT-42C1',
        sequence_number: 101,
        device_uptime_seconds: 1820,
        sensor_valid: true,
        temperature_c: 5.4,
        event_type: 'boot',
        data_source: 'simulated',
        notes: 'Simulated Field Unit B boot telemetry',
      },
    },
    {
      minutesAgo: 10,
      payload: {
        device_id: 'VC-SIM-02',
        boot_session_id: 'BOOT-42C1',
        sequence_number: 102,
        device_uptime_seconds: 2720,
        sensor_valid: true,
        temperature_c: 5.1,
        event_type: 'periodic_reading',
        data_source: 'simulated',
      },
    },
    {
      minutesAgo: 0.3,
      payload: {
        device_id: 'VC-SIM-02',
        boot_session_id: 'BOOT-42C1',
        sequence_number: 103,
        device_uptime_seconds: 3300,
        sensor_valid: true,
        temperature_c: 5.3,
        event_type: 'periodic_reading',
        data_source: 'simulated',
      },
    },
  ];
}

export function buildScenarioPayload(params: {
  scenario: Exclude<SimulatorScenarioKey, 'stale'>;
  deviceId: string;
  bootSessionId: string;
  sequenceNumber: number;
  deviceUptimeSeconds: number;
}): TelemetryIngestPayload {
  const { scenario, deviceId, bootSessionId, sequenceNumber, deviceUptimeSeconds } = params;

  switch (scenario) {
    case 'normal':
      return {
        device_id: deviceId,
        boot_session_id: bootSessionId,
        sequence_number: sequenceNumber,
        device_uptime_seconds: deviceUptimeSeconds,
        sensor_valid: true,
        temperature_c: 4.6,
        event_type: 'periodic_reading',
        data_source: 'simulated',
        notes: 'Simulated normal telemetry reading (2–8 °C)',
      };
    case 'low':
      return {
        device_id: deviceId,
        boot_session_id: bootSessionId,
        sequence_number: sequenceNumber,
        device_uptime_seconds: deviceUptimeSeconds,
        sensor_valid: true,
        temperature_c: 1.2,
        event_type: 'alert_low',
        data_source: 'simulated',
        notes: 'Simulated low temperature excursion (< 2.0 °C freeze risk)',
      };
    case 'high':
      return {
        device_id: deviceId,
        boot_session_id: bootSessionId,
        sequence_number: sequenceNumber,
        device_uptime_seconds: deviceUptimeSeconds,
        sensor_valid: true,
        temperature_c: 9.8,
        event_type: 'alert_high',
        data_source: 'simulated',
        notes: 'Simulated high temperature excursion (> 8.0 °C heat alert)',
      };
    case 'invalid':
      return {
        device_id: deviceId,
        boot_session_id: bootSessionId,
        sequence_number: sequenceNumber,
        device_uptime_seconds: deviceUptimeSeconds,
        sensor_valid: false,
        temperature_c: null,
        raw_temperature_c: 99.9,
        event_type: 'sensor_fault',
        data_source: 'simulated',
        notes: 'Simulated sensor fault (raw sentinel 99.9 °C suppressed)',
      };
    case 'recovery':
      return {
        device_id: deviceId,
        boot_session_id: bootSessionId,
        sequence_number: sequenceNumber,
        device_uptime_seconds: deviceUptimeSeconds,
        sensor_valid: true,
        temperature_c: 4.4,
        event_type: 'recovery',
        data_source: 'simulated',
        notes: 'Simulated recovery back within nominal 2.0–8.0 °C range',
      };
  }
}
