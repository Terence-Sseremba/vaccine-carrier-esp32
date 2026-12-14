import type {
  DeviceStatusSummary,
  PaginatedResponse,
  ReadingState,
  StoredEvent,
  StoredReading,
  TelemetryIngestPayload,
} from '../../../shared/src/index.js';

const API_BASE_URL = (import.meta.env.VITE_API_BASE_URL ?? '').trim().replace(/\/+$/, '');

export function apiUrl(path: string): string {
  return `${API_BASE_URL}${path}`;
}

export interface HealthResponse {
  status: string;
  contract_version: string;
  server_time: string;
  database: string;
  stale_threshold_seconds: number;
  nominal_range_c: { min: number; max: number };
  simulator_enabled: boolean;
  disclaimer: string;
}

export interface ApiSubmissionResult {
  id: string;
  httpStatus: number;
  statusLabel: string;
  ok: boolean;
  timestampIso: string;
  summary: string;
}

export async function fetchHealth(): Promise<HealthResponse> {
  const res = await fetch(apiUrl('/api/v1/health'));
  if (!res.ok) {
    throw new Error(`Health check failed (HTTP ${res.status})`);
  }
  return res.json();
}

export async function fetchDevices(): Promise<{
  items: DeviceStatusSummary[];
  server_time: string;
}> {
  const res = await fetch(apiUrl('/api/v1/devices'));
  if (!res.ok) {
    throw new Error(`Failed to fetch devices (HTTP ${res.status})`);
  }
  return res.json();
}

export async function fetchReadings(params: {
  deviceId?: string;
  states?: ReadingState[];
  sensorValid?: 'all' | 'valid' | 'invalid';
  bootSessionId?: string;
  sort?: 'newest' | 'oldest';
  limit?: number;
}): Promise<PaginatedResponse<StoredReading>> {
  const qs = new URLSearchParams();
  if (params.deviceId) qs.set('device_id', params.deviceId);
  if (params.states && params.states.length > 0) qs.set('state', params.states.join(','));
  if (params.sensorValid === 'valid') qs.set('sensor_valid', 'true');
  if (params.sensorValid === 'invalid') qs.set('sensor_valid', 'false');
  if (params.bootSessionId) qs.set('boot_session_id', params.bootSessionId);
  if (params.sort) qs.set('sort', params.sort);
  qs.set('limit', String(params.limit ?? 100));

  const res = await fetch(apiUrl(`/api/v1/readings?${qs.toString()}`));
  if (!res.ok) {
    throw new Error(`Failed to fetch readings (HTTP ${res.status})`);
  }
  return res.json();
}

export async function fetchEvents(params: {
  deviceId?: string;
  bootSessionId?: string;
  sort?: 'newest' | 'oldest';
  limit?: number;
}): Promise<PaginatedResponse<StoredEvent>> {
  const qs = new URLSearchParams();
  if (params.deviceId) qs.set('device_id', params.deviceId);
  if (params.bootSessionId) qs.set('boot_session_id', params.bootSessionId);
  if (params.sort) qs.set('sort', params.sort);
  qs.set('limit', String(params.limit ?? 100));

  const res = await fetch(apiUrl(`/api/v1/events?${qs.toString()}`));
  if (!res.ok) {
    throw new Error(`Failed to fetch events (HTTP ${res.status})`);
  }
  return res.json();
}

export async function submitTelemetry(
  payload: TelemetryIngestPayload | Record<string, unknown>,
  apiKey: string | null,
): Promise<{ httpStatus: number; ok: boolean; body: Record<string, unknown> }> {
  const headers: Record<string, string> = {
    'Content-Type': 'application/json',
  };
  if (apiKey && apiKey.trim().length > 0) {
    headers['X-API-Key'] = apiKey.trim();
  }

  const res = await fetch(apiUrl('/api/v1/telemetry'), {
    method: 'POST',
    headers,
    body: JSON.stringify(payload),
  });
  const body = (await res.json().catch(() => ({}))) as Record<string, unknown>;
  return { httpStatus: res.status, ok: res.ok, body };
}

export async function triggerStaleSimulation(
  deviceId: string,
  minutesAgo: number,
  apiKey: string | null,
): Promise<{ httpStatus: number; ok: boolean; body: Record<string, unknown> }> {
  const headers: Record<string, string> = {
    'Content-Type': 'application/json',
  };
  if (apiKey && apiKey.trim().length > 0) {
    headers['X-API-Key'] = apiKey.trim();
  }

  const res = await fetch(apiUrl('/api/v1/simulator/stale'), {
    method: 'POST',
    headers,
    body: JSON.stringify({ device_id: deviceId, minutes_ago: minutesAgo }),
  });
  const body = (await res.json().catch(() => ({}))) as Record<string, unknown>;
  return { httpStatus: res.status, ok: res.ok, body };
}

export async function triggerSeedSimulation(
  apiKey: string | null,
): Promise<{ httpStatus: number; ok: boolean; body: Record<string, unknown> }> {
  const headers: Record<string, string> = {
    'Content-Type': 'application/json',
  };
  if (apiKey && apiKey.trim().length > 0) {
    headers['X-API-Key'] = apiKey.trim();
  }

  const res = await fetch(apiUrl('/api/v1/simulator/seed'), {
    method: 'POST',
    headers,
  });
  const body = (await res.json().catch(() => ({}))) as Record<string, unknown>;
  return { httpStatus: res.status, ok: res.ok, body };
}

export async function triggerResetSimulation(
  deviceId: string | undefined,
  apiKey: string | null,
): Promise<{ httpStatus: number; ok: boolean; body: Record<string, unknown> }> {
  const headers: Record<string, string> = {
    'Content-Type': 'application/json',
  };
  if (apiKey && apiKey.trim().length > 0) {
    headers['X-API-Key'] = apiKey.trim();
  }

  const res = await fetch(apiUrl('/api/v1/simulator/reset'), {
    method: 'POST',
    headers,
    body: JSON.stringify(deviceId ? { device_id: deviceId } : {}),
  });
  const body = (await res.json().catch(() => ({}))) as Record<string, unknown>;
  return { httpStatus: res.status, ok: res.ok, body };
}
