import { z } from 'zod';

export const API_CONTRACT_VERSION = '1.0.0';
export const NOMINAL_TEMP_MIN_C = 2.0;
export const NOMINAL_TEMP_MAX_C = 8.0;
export const DEFAULT_STALE_THRESHOLD_SECONDS = 300;
export const SENSOR_PHYSICAL_MIN_C = -55.0;
export const SENSOR_PHYSICAL_MAX_C = 125.0;

export const PROTOTYPE_DISCLAIMER =
  'University Prototype — Complementary Monitor (Not a Certified Medical Device)';

export const DATA_SOURCES = ['simulated', 'device'] as const;
export type DataSource = (typeof DATA_SOURCES)[number];

export const INGEST_EVENT_TYPES = [
  'periodic_reading',
  'alert_low',
  'alert_high',
  'sensor_fault',
  'recovery',
  'boot',
  'heartbeat',
] as const;
export type IngestEventType = (typeof INGEST_EVENT_TYPES)[number];

export const SYSTEM_EVENT_TYPES = [
  'alert_low',
  'alert_high',
  'sensor_fault',
  'recovery',
  'stale_detected',
  'reconnected',
  'boot',
] as const;
export type SystemEventType = (typeof SYSTEM_EVENT_TYPES)[number];

export const READING_STATES = ['normal', 'low_alert', 'high_alert', 'invalid_sensor'] as const;
export type ReadingState = (typeof READING_STATES)[number];

export const OPERATIONAL_STATES = [
  'normal',
  'low_alert',
  'high_alert',
  'invalid_sensor',
  'stale',
] as const;
export type OperationalState = (typeof OPERATIONAL_STATES)[number];

export const EVENT_SEVERITIES = ['info', 'warning', 'critical'] as const;
export type EventSeverity = (typeof EVENT_SEVERITIES)[number];

const identifierRegex = /^[A-Za-z0-9_-]{3,64}$/;

export const telemetryIngestSchema = z
  .object({
    device_id: z
      .string({ error: 'device_id is required' })
      .trim()
      .regex(
        identifierRegex,
        'device_id must be 3-64 characters using only letters, numbers, hyphens, or underscores',
      ),
    boot_session_id: z
      .string({ error: 'boot_session_id is required' })
      .trim()
      .regex(
        identifierRegex,
        'boot_session_id must be 3-64 characters using only letters, numbers, hyphens, or underscores',
      ),
    sequence_number: z
      .number({ error: 'sequence_number is required' })
      .int('sequence_number must be an integer')
      .min(0, 'sequence_number must be >= 0')
      .max(2_147_483_647, 'sequence_number exceeds 32-bit integer limit'),
    device_uptime_seconds: z
      .number({ error: 'device_uptime_seconds is required' })
      .int('device_uptime_seconds must be an integer')
      .min(0, 'device_uptime_seconds must be >= 0'),
    sensor_valid: z.boolean({ error: 'sensor_valid must be a boolean' }),
    temperature_c: z.number().finite('temperature_c must be a finite number').nullable().optional(),
    raw_temperature_c: z
      .number()
      .finite('raw_temperature_c must be a finite number')
      .nullable()
      .optional(),
    event_type: z.enum(INGEST_EVENT_TYPES, {
      error: 'event_type is required',
    }),
    data_source: z.enum(DATA_SOURCES).default('simulated'),
    notes: z.string().trim().max(280, 'notes must be at most 280 characters').nullable().optional(),
  })
  .strict()
  .superRefine((data, ctx) => {
    if (data.sensor_valid) {
      if (data.temperature_c === undefined || data.temperature_c === null) {
        ctx.addIssue({
          code: 'custom',
          path: ['temperature_c'],
          message: 'temperature_c is required when sensor_valid is true',
        });
      } else if (
        data.temperature_c < SENSOR_PHYSICAL_MIN_C ||
        data.temperature_c > SENSOR_PHYSICAL_MAX_C
      ) {
        ctx.addIssue({
          code: 'custom',
          path: ['temperature_c'],
          message: `temperature_c must be between ${SENSOR_PHYSICAL_MIN_C} and ${SENSOR_PHYSICAL_MAX_C} °C when sensor_valid is true`,
        });
      }
    }
  });

export type TelemetryIngestPayload = z.infer<typeof telemetryIngestSchema>;

export interface StoredReading {
  id: number;
  device_id: string;
  boot_session_id: string;
  sequence_number: number;
  device_uptime_seconds: number;
  sensor_valid: boolean;
  temperature_c: number | null;
  raw_temperature_c: number | null;
  event_type: IngestEventType;
  reading_state: ReadingState;
  data_source: DataSource;
  is_simulated: boolean;
  notes: string | null;
  received_at: string;
}

export interface StoredEvent {
  id: number;
  device_id: string;
  reading_id: number | null;
  boot_session_id: string;
  sequence_number: number | null;
  event_type: SystemEventType;
  severity: EventSeverity;
  previous_state: OperationalState | null;
  new_state: OperationalState;
  message: string;
  data_source: DataSource;
  is_simulated: boolean;
  created_at: string;
}

export interface DeviceStatusSummary {
  device_id: string;
  display_name: string;
  data_source: DataSource;
  is_simulated: boolean;
  operational_state: OperationalState | 'no_data';
  is_stale: boolean;
  age_seconds: number | null;
  server_time: string;
  stale_threshold_seconds: number;
  nominal_range_c: {
    min: number;
    max: number;
  };
  latest_reading: StoredReading | null;
  total_readings: number;
  total_events: number;
}

export interface TelemetryIngestResponse {
  status: 'accepted' | 'duplicate';
  duplicate: boolean;
  contract_version: string;
  reading: StoredReading;
  generated_events: StoredEvent[];
}

export interface PaginatedResponse<T> {
  items: T[];
  total: number;
  limit: number;
  offset: number;
  server_time: string;
}
