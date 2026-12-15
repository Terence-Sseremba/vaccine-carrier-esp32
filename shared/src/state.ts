import {
  DEFAULT_STALE_THRESHOLD_SECONDS,
  NOMINAL_TEMP_MAX_C,
  NOMINAL_TEMP_MIN_C,
  type OperationalState,
  type ReadingState,
} from './contract.js';

/**
 * Classifies a single reading's thermal/sensor state without staleness.
 * Nominal safe cold-chain range: 2.0 °C to 8.0 °C inclusive.
 */
export function evaluateReadingState(
  sensorValid: boolean,
  temperatureC: number | null | undefined,
): ReadingState {
  if (
    !sensorValid ||
    temperatureC === null ||
    temperatureC === undefined ||
    !Number.isFinite(temperatureC)
  ) {
    return 'invalid_sensor';
  }
  if (temperatureC < NOMINAL_TEMP_MIN_C) {
    return 'low_alert';
  }
  if (temperatureC > NOMINAL_TEMP_MAX_C) {
    return 'high_alert';
  }
  return 'normal';
}

/**
 * Evaluates live operational state for a device.
 * CRITICAL SAFETY RULE: Staleness always overrides any prior safe/normal state
 * so an old reading is never presented as a current safe reading.
 */
export function evaluateOperationalState(params: {
  latestReadingState: ReadingState | null;
  lastReceivedAtIso: string | null;
  nowMs?: number;
  staleThresholdSeconds?: number;
}): {
  operationalState: OperationalState | 'no_data';
  isStale: boolean;
  ageSeconds: number | null;
} {
  const {
    latestReadingState,
    lastReceivedAtIso,
    nowMs = Date.now(),
    staleThresholdSeconds = DEFAULT_STALE_THRESHOLD_SECONDS,
  } = params;

  if (!latestReadingState || !lastReceivedAtIso) {
    return {
      operationalState: 'no_data',
      isStale: false,
      ageSeconds: null,
    };
  }

  const receivedMs = Date.parse(lastReceivedAtIso);
  if (Number.isNaN(receivedMs)) {
    return {
      operationalState: 'stale',
      isStale: true,
      ageSeconds: null,
    };
  }

  const ageSeconds = Math.max(0, Math.floor((nowMs - receivedMs) / 1000));
  const isStale = ageSeconds > staleThresholdSeconds;

  return {
    operationalState: isStale ? 'stale' : latestReadingState,
    isStale,
    ageSeconds,
  };
}

/**
 * Formats integer seconds as HHh MMm SSs for independent device uptime display.
 */
export function formatUptimeSeconds(totalSeconds: number): string {
  const safe = Math.max(0, Math.floor(totalSeconds));
  const hours = Math.floor(safe / 3600);
  const minutes = Math.floor((safe % 3600) / 60);
  const seconds = safe % 60;
  const hh = String(hours).padStart(2, '0');
  const mm = String(minutes).padStart(2, '0');
  const ss = String(seconds).padStart(2, '0');
  return `${hh}h ${mm}m ${ss}s`;
}

/**
 * Formats elapsed seconds since server receipt time into a concise relative string.
 */
export function formatRelativeAge(ageSeconds: number | null): string {
  if (ageSeconds === null) return 'Never';
  if (ageSeconds < 60) return `${ageSeconds}s ago`;
  const minutes = Math.floor(ageSeconds / 60);
  if (minutes < 60) return `${minutes}m ago`;
  const hours = Math.floor(minutes / 60);
  const remMinutes = minutes % 60;
  return remMinutes > 0 ? `${hours}h ${remMinutes}m ago` : `${hours}h ago`;
}

/**
 * Formats an ISO-8601 timestamp into concise tabular UTC string: "YYYY-MM-DD HH:MM:SS UTC".
 */
export function formatUtcTimestamp(iso: string | null | undefined): string {
  if (!iso) return '—';
  const date = new Date(iso);
  if (Number.isNaN(date.getTime())) return '—';
  const pad = (n: number) => String(n).padStart(2, '0');
  return (
    `${date.getUTCFullYear()}-${pad(date.getUTCMonth() + 1)}-${pad(date.getUTCDate())} ` +
    `${pad(date.getUTCHours())}:${pad(date.getUTCMinutes())}:${pad(date.getUTCSeconds())} UTC`
  );
}
