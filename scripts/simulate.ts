import dotenv from 'dotenv';
import { buildScenarioPayload, type SimulatorScenarioKey } from '../shared/src/index.js';

dotenv.config();

const apiBase = (process.env.API_BASE_URL ?? 'http://localhost:4000').replace(/\/$/, '');
const apiKey = process.env.INGEST_API_KEY ?? 'local-dev-prototype-ingest-key-001';
const deviceId = process.env.SIM_DEVICE_ID ?? 'VC-SIM-01';
const bootSessionId = process.env.SIM_BOOT_SESSION_ID ?? 'BOOT-89A4';

const scenarioArg = (process.argv[2] ?? 'demo') as
  SimulatorScenarioKey | 'demo' | 'malformed' | 'unauthorized';

async function postJson(
  endpoint: string,
  body: unknown,
  includeAuth = true,
): Promise<{ status: number; data: unknown }> {
  const headers: Record<string, string> = {
    'Content-Type': 'application/json',
  };
  if (includeAuth) {
    headers['X-API-Key'] = apiKey;
  }

  const response = await fetch(`${apiBase}${endpoint}`, {
    method: 'POST',
    headers,
    body: JSON.stringify(body),
  });

  const data = await response.json().catch(() => ({}));
  return { status: response.status, data };
}

async function getNextSequence(): Promise<{ seq: number; uptime: number }> {
  const res = await fetch(`${apiBase}/api/v1/devices/${encodeURIComponent(deviceId)}/status`);
  if (!res.ok) {
    return { seq: 1, uptime: 120 };
  }
  const status = (await res.json()) as {
    latest_reading?: { sequence_number: number; device_uptime_seconds: number } | null;
  };
  const latest = status.latest_reading;
  return {
    seq: (latest?.sequence_number ?? 0) + 1,
    uptime: (latest?.device_uptime_seconds ?? 0) + 60,
  };
}

async function run(): Promise<void> {
  if (scenarioArg === 'stale') {
    const res = await postJson('/api/v1/simulator/stale', {
      device_id: deviceId,
      minutes_ago: 18,
    });
    console.log(`[SIMULATOR stale] HTTP ${res.status}`, JSON.stringify(res.data, null, 2));
    return;
  }

  if (scenarioArg === 'malformed') {
    const res = await postJson('/api/v1/telemetry', {
      device_id: deviceId,
      sequence_number: 999,
      temperature_c: 4.5,
      // Intentionally missing boot_session_id, device_uptime_seconds, sensor_valid, event_type
    });
    console.log(`[SIMULATOR malformed] HTTP ${res.status}`, JSON.stringify(res.data, null, 2));
    return;
  }

  if (scenarioArg === 'unauthorized') {
    const { seq, uptime } = await getNextSequence();
    const payload = buildScenarioPayload({
      scenario: 'normal',
      deviceId,
      bootSessionId,
      sequenceNumber: seq,
      deviceUptimeSeconds: uptime,
    });
    const res = await postJson('/api/v1/telemetry', payload, false);
    console.log(`[SIMULATOR unauthorized] HTTP ${res.status}`, JSON.stringify(res.data, null, 2));
    return;
  }

  if (scenarioArg === 'demo') {
    const sequence: Array<Exclude<SimulatorScenarioKey, 'stale'>> = [
      'normal',
      'low',
      'high',
      'invalid',
      'recovery',
    ];
    let { seq, uptime } = await getNextSequence();

    for (const step of sequence) {
      const payload = buildScenarioPayload({
        scenario: step,
        deviceId,
        bootSessionId,
        sequenceNumber: seq,
        deviceUptimeSeconds: uptime,
      });
      const res = await postJson('/api/v1/telemetry', payload);
      console.log(`[SIMULATOR ${step}] Seq #${seq} -> HTTP ${res.status}`);
      seq += 1;
      uptime += 60;
    }

    // Also demonstrate idempotent duplicate handling on last sequence number
    const dupPayload = buildScenarioPayload({
      scenario: 'recovery',
      deviceId,
      bootSessionId,
      sequenceNumber: seq - 1,
      deviceUptimeSeconds: uptime - 60,
    });
    const dupRes = await postJson('/api/v1/telemetry', dupPayload);
    console.log(`[SIMULATOR duplicate] Seq #${seq - 1} -> HTTP ${dupRes.status}`);
    return;
  }

  const allowed: Array<Exclude<SimulatorScenarioKey, 'stale'>> = [
    'normal',
    'low',
    'high',
    'invalid',
    'recovery',
  ];
  if (!allowed.includes(scenarioArg)) {
    console.error(
      `Unknown scenario '${scenarioArg}'. Use one of: demo, normal, low, high, invalid, recovery, stale, malformed, unauthorized`,
    );
    process.exit(1);
  }

  const { seq, uptime } = await getNextSequence();
  const payload = buildScenarioPayload({
    scenario: scenarioArg,
    deviceId,
    bootSessionId,
    sequenceNumber: seq,
    deviceUptimeSeconds: uptime,
  });
  const res = await postJson('/api/v1/telemetry', payload);
  console.log(`[SIMULATOR ${scenarioArg}] HTTP ${res.status}`, JSON.stringify(res.data, null, 2));
}

run().catch((err) => {
  console.error('[SIMULATOR] Failed:', err);
  process.exit(1);
});
