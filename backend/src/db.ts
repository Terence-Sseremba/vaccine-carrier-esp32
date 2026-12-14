import fs from 'node:fs';
import path from 'node:path';
import { DatabaseSync, type SQLInputValue } from 'node:sqlite';
import {
  API_CONTRACT_VERSION,
  DEFAULT_SIMULATED_DEVICES,
  NOMINAL_TEMP_MAX_C,
  NOMINAL_TEMP_MIN_C,
  evaluateOperationalState,
  evaluateReadingState,
  getSeedFixtures,
  type DataSource,
  type DeviceStatusSummary,
  type EventSeverity,
  type IngestEventType,
  type OperationalState,
  type ReadingState,
  type StoredEvent,
  type StoredReading,
  type SystemEventType,
  type TelemetryIngestPayload,
  type TelemetryIngestResponse,
} from '../../shared/src/index.js';

interface DeviceRow {
  device_id: string;
  display_name: string;
  data_source: string;
  created_at: string;
  last_received_at: string | null;
}

interface ReadingRow {
  id: number;
  device_id: string;
  boot_session_id: string;
  sequence_number: number;
  device_uptime_seconds: number;
  sensor_valid: number;
  temperature_c: number | null;
  raw_temperature_c: number | null;
  event_type: string;
  reading_state: string;
  data_source: string;
  is_simulated: number;
  notes: string | null;
  received_at: string;
}

interface EventRow {
  id: number;
  device_id: string;
  reading_id: number | null;
  boot_session_id: string;
  sequence_number: number | null;
  event_type: string;
  severity: string;
  previous_state: string | null;
  new_state: string;
  message: string;
  data_source: string;
  is_simulated: number;
  created_at: string;
}

export interface ReadingsQueryFilters {
  deviceId?: string;
  states?: ReadingState[];
  sensorValid?: boolean;
  bootSessionId?: string;
  dataSource?: DataSource;
  from?: string;
  to?: string;
  sort?: 'newest' | 'oldest';
  limit?: number;
  offset?: number;
}

export interface EventsQueryFilters {
  deviceId?: string;
  eventTypes?: SystemEventType[];
  severity?: EventSeverity;
  bootSessionId?: string;
  sort?: 'newest' | 'oldest';
  limit?: number;
  offset?: number;
}

function mapReadingRow(row: ReadingRow): StoredReading {
  return {
    id: row.id,
    device_id: row.device_id,
    boot_session_id: row.boot_session_id,
    sequence_number: row.sequence_number,
    device_uptime_seconds: row.device_uptime_seconds,
    sensor_valid: row.sensor_valid === 1,
    temperature_c: row.temperature_c,
    raw_temperature_c: row.raw_temperature_c,
    event_type: row.event_type as IngestEventType,
    reading_state: row.reading_state as ReadingState,
    data_source: row.data_source as DataSource,
    is_simulated: row.is_simulated === 1,
    notes: row.notes,
    received_at: row.received_at,
  };
}

function mapEventRow(row: EventRow): StoredEvent {
  return {
    id: row.id,
    device_id: row.device_id,
    reading_id: row.reading_id,
    boot_session_id: row.boot_session_id,
    sequence_number: row.sequence_number,
    event_type: row.event_type as SystemEventType,
    severity: row.severity as EventSeverity,
    previous_state: (row.previous_state as OperationalState | null) ?? null,
    new_state: row.new_state as OperationalState,
    message: row.message,
    data_source: row.data_source as DataSource,
    is_simulated: row.is_simulated === 1,
    created_at: row.created_at,
  };
}

function resolveDisplayName(deviceId: string): string {
  const known = DEFAULT_SIMULATED_DEVICES.find((d) => d.device_id === deviceId);
  return known ? known.display_name : deviceId;
}

export class TelemetryStore {
  private readonly db: DatabaseSync;
  private readonly staleThresholdSeconds: number;

  constructor(databasePath: string, staleThresholdSeconds = 300) {
    this.staleThresholdSeconds = staleThresholdSeconds;

    if (databasePath !== ':memory:') {
      fs.mkdirSync(path.dirname(databasePath), { recursive: true });
    }

    this.db = new DatabaseSync(databasePath);
    this.db.exec('PRAGMA foreign_keys = ON;');
    if (databasePath !== ':memory:') {
      this.db.exec('PRAGMA journal_mode = WAL;');
    }
    this.initSchema();
  }

  private initSchema(): void {
    this.db.exec(`
      CREATE TABLE IF NOT EXISTS devices (
        device_id TEXT PRIMARY KEY,
        display_name TEXT NOT NULL,
        data_source TEXT NOT NULL DEFAULT 'simulated',
        created_at TEXT NOT NULL,
        last_received_at TEXT
      );

      CREATE TABLE IF NOT EXISTS readings (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        device_id TEXT NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
        boot_session_id TEXT NOT NULL,
        sequence_number INTEGER NOT NULL,
        device_uptime_seconds INTEGER NOT NULL,
        sensor_valid INTEGER NOT NULL,
        temperature_c REAL,
        raw_temperature_c REAL,
        event_type TEXT NOT NULL,
        reading_state TEXT NOT NULL,
        data_source TEXT NOT NULL,
        is_simulated INTEGER NOT NULL,
        notes TEXT,
        received_at TEXT NOT NULL,
        UNIQUE(device_id, boot_session_id, sequence_number)
      );

      CREATE TABLE IF NOT EXISTS events (
        id INTEGER PRIMARY KEY AUTOINCREMENT,
        device_id TEXT NOT NULL REFERENCES devices(device_id) ON DELETE CASCADE,
        reading_id INTEGER REFERENCES readings(id) ON DELETE SET NULL,
        boot_session_id TEXT NOT NULL,
        sequence_number INTEGER,
        event_type TEXT NOT NULL,
        severity TEXT NOT NULL,
        previous_state TEXT,
        new_state TEXT NOT NULL,
        message TEXT NOT NULL,
        data_source TEXT NOT NULL,
        is_simulated INTEGER NOT NULL,
        created_at TEXT NOT NULL
      );

      CREATE INDEX IF NOT EXISTS idx_readings_device_received
        ON readings(device_id, received_at DESC, id DESC);
      CREATE INDEX IF NOT EXISTS idx_readings_state
        ON readings(reading_state);
      CREATE INDEX IF NOT EXISTS idx_readings_session
        ON readings(boot_session_id);
      CREATE INDEX IF NOT EXISTS idx_events_device_created
        ON events(device_id, created_at DESC, id DESC);
      CREATE INDEX IF NOT EXISTS idx_events_type
        ON events(event_type);
    `);
  }

  ping(): boolean {
    const row = this.db.prepare('SELECT 1 AS ok').get() as { ok: number } | undefined;
    return row?.ok === 1;
  }

  close(): void {
    this.db.close();
  }

  countAllReadings(): number {
    const row = this.db.prepare('SELECT COUNT(*) AS count FROM readings').get() as {
      count: number;
    };
    return Number(row.count);
  }

  ingestTelemetry(
    payload: TelemetryIngestPayload,
    receivedAtIso: string = new Date().toISOString(),
  ): TelemetryIngestResponse {
    const existing = this.db
      .prepare(
        `SELECT * FROM readings
         WHERE device_id = ? AND boot_session_id = ? AND sequence_number = ?`,
      )
      .get(payload.device_id, payload.boot_session_id, payload.sequence_number) as unknown as
      ReadingRow | undefined;

    if (existing) {
      return {
        status: 'duplicate',
        duplicate: true,
        contract_version: API_CONTRACT_VERSION,
        reading: mapReadingRow(existing),
        generated_events: [],
      };
    }

    const readingState = evaluateReadingState(payload.sensor_valid, payload.temperature_c);
    const dataSource: DataSource = payload.data_source ?? 'simulated';
    const isSimulated = dataSource === 'simulated' ? 1 : 0;
    const storedTemp = payload.sensor_valid ? (payload.temperature_c ?? null) : null;
    const rawTemp =
      payload.raw_temperature_c !== undefined
        ? payload.raw_temperature_c
        : !payload.sensor_valid && payload.temperature_c !== undefined
          ? payload.temperature_c
          : null;

    this.db.exec('BEGIN IMMEDIATE');
    try {
      // Ensure device record exists
      this.db
        .prepare(
          `INSERT INTO devices (device_id, display_name, data_source, created_at, last_received_at)
           VALUES (?, ?, ?, ?, ?)
           ON CONFLICT(device_id) DO UPDATE SET
             last_received_at = CASE
               WHEN devices.last_received_at IS NULL OR excluded.last_received_at >= devices.last_received_at
               THEN excluded.last_received_at
               ELSE devices.last_received_at
             END`,
        )
        .run(
          payload.device_id,
          resolveDisplayName(payload.device_id),
          dataSource,
          receivedAtIso,
          receivedAtIso,
        );

      // Inspect previous reading before inserting the new one
      const previousReading = this.db
        .prepare(
          `SELECT * FROM readings
           WHERE device_id = ?
           ORDER BY received_at DESC, id DESC
           LIMIT 1`,
        )
        .get(payload.device_id) as unknown as ReadingRow | undefined;

      const insertReading = this.db
        .prepare(
          `INSERT INTO readings (
             device_id, boot_session_id, sequence_number, device_uptime_seconds,
             sensor_valid, temperature_c, raw_temperature_c, event_type,
             reading_state, data_source, is_simulated, notes, received_at
           ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
        )
        .run(
          payload.device_id,
          payload.boot_session_id,
          payload.sequence_number,
          payload.device_uptime_seconds,
          payload.sensor_valid ? 1 : 0,
          storedTemp,
          rawTemp,
          payload.event_type,
          readingState,
          dataSource,
          isSimulated,
          payload.notes ?? null,
          receivedAtIso,
        );

      const readingId = Number(insertReading.lastInsertRowid);
      const insertedRow = this.db
        .prepare('SELECT * FROM readings WHERE id = ?')
        .get(readingId) as unknown as ReadingRow;

      const generatedEvents = this.deriveAndInsertEvents({
        reading: mapReadingRow(insertedRow),
        previousReading: previousReading ? mapReadingRow(previousReading) : null,
      });

      this.db.exec('COMMIT');

      return {
        status: 'accepted',
        duplicate: false,
        contract_version: API_CONTRACT_VERSION,
        reading: mapReadingRow(insertedRow),
        generated_events: generatedEvents,
      };
    } catch (error) {
      this.db.exec('ROLLBACK');
      throw error;
    }
  }

  private deriveAndInsertEvents(params: {
    reading: StoredReading;
    previousReading: StoredReading | null;
  }): StoredEvent[] {
    const { reading, previousReading } = params;
    const eventsToCreate: Array<{
      event_type: SystemEventType;
      severity: EventSeverity;
      previous_state: OperationalState | null;
      new_state: OperationalState;
      message: string;
    }> = [];

    const prevState: OperationalState | null = previousReading
      ? previousReading.reading_state
      : null;

    // Detect connectivity gap / reconnection relative to previous packet receipt
    if (previousReading) {
      const gapSeconds = Math.floor(
        (Date.parse(reading.received_at) - Date.parse(previousReading.received_at)) / 1000,
      );
      if (gapSeconds > this.staleThresholdSeconds) {
        const gapMinutes = Math.round(gapSeconds / 60);
        eventsToCreate.push({
          event_type: 'reconnected',
          severity: 'info',
          previous_state: 'stale',
          new_state: reading.reading_state,
          message: `Telemetry resumed after ${gapMinutes}m silence gap (Seq #${String(reading.sequence_number).padStart(4, '0')}).`,
        });
      }
    }

    if (reading.event_type === 'boot') {
      eventsToCreate.push({
        event_type: 'boot',
        severity: 'info',
        previous_state: prevState,
        new_state: reading.reading_state,
        message: `New boot session ${reading.boot_session_id} started (uptime ${reading.device_uptime_seconds}s).`,
      });
    }

    if (reading.reading_state === 'invalid_sensor') {
      const rawNote =
        reading.raw_temperature_c !== null
          ? ` Raw value ${reading.raw_temperature_c.toFixed(1)} °C suppressed.`
          : '';
      eventsToCreate.push({
        event_type: 'sensor_fault',
        severity: 'critical',
        previous_state: prevState,
        new_state: 'invalid_sensor',
        message: `Invalid sensor reading detected on ${reading.device_id}.${rawNote}`,
      });
    } else if (reading.reading_state === 'low_alert' && prevState !== 'low_alert') {
      eventsToCreate.push({
        event_type: 'alert_low',
        severity: 'critical',
        previous_state: prevState,
        new_state: 'low_alert',
        message: `Low temperature excursion: ${reading.temperature_c?.toFixed(1)} °C (< ${NOMINAL_TEMP_MIN_C.toFixed(1)} °C freeze threshold).`,
      });
    } else if (reading.reading_state === 'high_alert' && prevState !== 'high_alert') {
      eventsToCreate.push({
        event_type: 'alert_high',
        severity: 'critical',
        previous_state: prevState,
        new_state: 'high_alert',
        message: `High temperature excursion: ${reading.temperature_c?.toFixed(1)} °C (> ${NOMINAL_TEMP_MAX_C.toFixed(1)} °C upper threshold).`,
      });
    } else if (
      reading.reading_state === 'normal' &&
      ((prevState !== null && prevState !== 'normal') || reading.event_type === 'recovery')
    ) {
      eventsToCreate.push({
        event_type: 'recovery',
        severity: 'info',
        previous_state: prevState,
        new_state: 'normal',
        message: `Recovered to nominal safe range (${reading.temperature_c?.toFixed(1)} °C within 2.0–8.0 °C).`,
      });
    }

    const inserted: StoredEvent[] = [];
    const stmt = this.db.prepare(
      `INSERT INTO events (
         device_id, reading_id, boot_session_id, sequence_number,
         event_type, severity, previous_state, new_state,
         message, data_source, is_simulated, created_at
       ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)`,
    );

    for (const ev of eventsToCreate) {
      const res = stmt.run(
        reading.device_id,
        reading.id,
        reading.boot_session_id,
        reading.sequence_number,
        ev.event_type,
        ev.severity,
        ev.previous_state,
        ev.new_state,
        ev.message,
        reading.data_source,
        reading.is_simulated ? 1 : 0,
        reading.received_at,
      );
      const row = this.db
        .prepare('SELECT * FROM events WHERE id = ?')
        .get(Number(res.lastInsertRowid)) as unknown as EventRow;
      inserted.push(mapEventRow(row));
    }

    return inserted;
  }

  listDevices(nowMs: number = Date.now()): DeviceStatusSummary[] {
    const devices = this.db
      .prepare('SELECT * FROM devices ORDER BY device_id ASC')
      .all() as unknown as DeviceRow[];

    return devices.map((device) => this.buildDeviceStatus(device, nowMs));
  }

  getDeviceStatus(deviceId: string, nowMs: number = Date.now()): DeviceStatusSummary | null {
    const device = this.db
      .prepare('SELECT * FROM devices WHERE device_id = ?')
      .get(deviceId) as unknown as DeviceRow | undefined;

    if (!device) {
      return null;
    }

    return this.buildDeviceStatus(device, nowMs);
  }

  private buildDeviceStatus(device: DeviceRow, nowMs: number): DeviceStatusSummary {
    const latestRow = this.db
      .prepare(
        `SELECT * FROM readings
         WHERE device_id = ?
         ORDER BY received_at DESC, id DESC
         LIMIT 1`,
      )
      .get(device.device_id) as unknown as ReadingRow | undefined;

    const latestReading = latestRow ? mapReadingRow(latestRow) : null;

    const counts = this.db
      .prepare(
        `SELECT
           (SELECT COUNT(*) FROM readings WHERE device_id = ?) AS total_readings,
           (SELECT COUNT(*) FROM events WHERE device_id = ?) AS total_events`,
      )
      .get(device.device_id, device.device_id) as {
      total_readings: number;
      total_events: number;
    };

    const evaluated = evaluateOperationalState({
      latestReadingState: latestReading ? latestReading.reading_state : null,
      lastReceivedAtIso: latestReading ? latestReading.received_at : null,
      nowMs,
      staleThresholdSeconds: this.staleThresholdSeconds,
    });

    const dataSource = (latestReading?.data_source ?? device.data_source) as DataSource;

    return {
      device_id: device.device_id,
      display_name: device.display_name,
      data_source: dataSource,
      is_simulated: dataSource === 'simulated',
      operational_state: evaluated.operationalState,
      is_stale: evaluated.isStale,
      age_seconds: evaluated.ageSeconds,
      server_time: new Date(nowMs).toISOString(),
      stale_threshold_seconds: this.staleThresholdSeconds,
      nominal_range_c: {
        min: NOMINAL_TEMP_MIN_C,
        max: NOMINAL_TEMP_MAX_C,
      },
      latest_reading: latestReading,
      total_readings: Number(counts.total_readings),
      total_events: Number(counts.total_events),
    };
  }

  queryReadings(filters: ReadingsQueryFilters = {}): {
    items: StoredReading[];
    total: number;
  } {
    const whereClauses: string[] = [];
    const params: SQLInputValue[] = [];

    if (filters.deviceId) {
      whereClauses.push('device_id = ?');
      params.push(filters.deviceId);
    }

    if (filters.states && filters.states.length > 0) {
      const placeholders = filters.states.map(() => '?').join(', ');
      whereClauses.push(`reading_state IN (${placeholders})`);
      params.push(...filters.states);
    }

    if (filters.sensorValid !== undefined) {
      whereClauses.push('sensor_valid = ?');
      params.push(filters.sensorValid ? 1 : 0);
    }

    if (filters.bootSessionId) {
      whereClauses.push('boot_session_id = ?');
      params.push(filters.bootSessionId);
    }

    if (filters.dataSource) {
      whereClauses.push('data_source = ?');
      params.push(filters.dataSource);
    }

    if (filters.from) {
      whereClauses.push('received_at >= ?');
      params.push(filters.from);
    }

    if (filters.to) {
      whereClauses.push('received_at <= ?');
      params.push(filters.to);
    }

    const whereSql = whereClauses.length > 0 ? `WHERE ${whereClauses.join(' AND ')}` : '';
    const orderSql =
      filters.sort === 'oldest'
        ? 'ORDER BY received_at ASC, id ASC'
        : 'ORDER BY received_at DESC, id DESC';
    const limit = Math.min(500, Math.max(1, filters.limit ?? 50));
    const offset = Math.max(0, filters.offset ?? 0);

    const totalRow = this.db
      .prepare(`SELECT COUNT(*) AS count FROM readings ${whereSql}`)
      .get(...params) as { count: number };

    const rows = this.db
      .prepare(`SELECT * FROM readings ${whereSql} ${orderSql} LIMIT ? OFFSET ?`)
      .all(...params, limit, offset) as unknown as ReadingRow[];

    return {
      items: rows.map(mapReadingRow),
      total: Number(totalRow.count),
    };
  }

  queryEvents(filters: EventsQueryFilters = {}): {
    items: StoredEvent[];
    total: number;
  } {
    const whereClauses: string[] = [];
    const params: SQLInputValue[] = [];

    if (filters.deviceId) {
      whereClauses.push('device_id = ?');
      params.push(filters.deviceId);
    }

    if (filters.eventTypes && filters.eventTypes.length > 0) {
      const placeholders = filters.eventTypes.map(() => '?').join(', ');
      whereClauses.push(`event_type IN (${placeholders})`);
      params.push(...filters.eventTypes);
    }

    if (filters.severity) {
      whereClauses.push('severity = ?');
      params.push(filters.severity);
    }

    if (filters.bootSessionId) {
      whereClauses.push('boot_session_id = ?');
      params.push(filters.bootSessionId);
    }

    const whereSql = whereClauses.length > 0 ? `WHERE ${whereClauses.join(' AND ')}` : '';
    const orderSql =
      filters.sort === 'oldest'
        ? 'ORDER BY created_at ASC, id ASC'
        : 'ORDER BY created_at DESC, id DESC';
    const limit = Math.min(500, Math.max(1, filters.limit ?? 50));
    const offset = Math.max(0, filters.offset ?? 0);

    const totalRow = this.db
      .prepare(`SELECT COUNT(*) AS count FROM events ${whereSql}`)
      .get(...params) as { count: number };

    const rows = this.db
      .prepare(`SELECT * FROM events ${whereSql} ${orderSql} LIMIT ? OFFSET ?`)
      .all(...params, limit, offset) as unknown as EventRow[];

    return {
      items: rows.map(mapEventRow),
      total: Number(totalRow.count),
    };
  }

  /**
   * Milestone 1 simulator helper: ages the latest simulated reading's server receipt
   * timestamp so reviewers can immediately verify stale/offline state override behavior.
   * Strictly scoped to is_simulated = 1 records.
   */
  simulateStaleDevice(
    deviceId: string,
    minutesAgo = 18,
    nowMs: number = Date.now(),
  ): { status: DeviceStatusSummary; event: StoredEvent } | null {
    const latestRow = this.db
      .prepare(
        `SELECT * FROM readings
         WHERE device_id = ? AND is_simulated = 1
         ORDER BY received_at DESC, id DESC
         LIMIT 1`,
      )
      .get(deviceId) as unknown as ReadingRow | undefined;

    if (!latestRow) {
      return null;
    }

    const agedIso = new Date(nowMs - minutesAgo * 60 * 1000).toISOString();
    const nowIso = new Date(nowMs).toISOString();

    this.db.exec('BEGIN IMMEDIATE');
    try {
      // Shift any simulated readings newer than agedIso back so ordering stays coherent
      const shiftMs = Math.max(0, Date.parse(latestRow.received_at) - Date.parse(agedIso));
      const allSimRows = this.db
        .prepare('SELECT id, received_at FROM readings WHERE device_id = ? AND is_simulated = 1')
        .all(deviceId) as Array<{ id: number; received_at: string }>;

      const updateReadingStmt = this.db.prepare('UPDATE readings SET received_at = ? WHERE id = ?');
      for (const row of allSimRows) {
        const shifted = new Date(Date.parse(row.received_at) - shiftMs).toISOString();
        updateReadingStmt.run(shifted, row.id);
      }

      this.db
        .prepare('UPDATE devices SET last_received_at = ? WHERE device_id = ?')
        .run(agedIso, deviceId);

      const evRes = this.db
        .prepare(
          `INSERT INTO events (
             device_id, reading_id, boot_session_id, sequence_number,
             event_type, severity, previous_state, new_state,
             message, data_source, is_simulated, created_at
           ) VALUES (?, ?, ?, ?, 'stale_detected', 'warning', ?, 'stale', ?, 'simulated', 1, ?)`,
        )
        .run(
          deviceId,
          latestRow.id,
          latestRow.boot_session_id,
          latestRow.sequence_number,
          latestRow.reading_state,
          `Simulated connectivity loss: last packet aged to ${minutesAgo}m ago (exceeds ${Math.round(this.staleThresholdSeconds / 60)}m freshness threshold).`,
          nowIso,
        );

      const evRow = this.db
        .prepare('SELECT * FROM events WHERE id = ?')
        .get(Number(evRes.lastInsertRowid)) as unknown as EventRow;

      this.db.exec('COMMIT');

      const status = this.getDeviceStatus(deviceId, nowMs);
      if (!status) {
        return null;
      }

      return { status, event: mapEventRow(evRow) };
    } catch (error) {
      this.db.exec('ROLLBACK');
      throw error;
    }
  }

  seedSimulatedFixtures(nowMs: number = Date.now()): {
    inserted: number;
    duplicates: number;
  } {
    const fixtures = getSeedFixtures();
    let inserted = 0;
    let duplicates = 0;

    for (const fixture of fixtures) {
      const receivedAtIso = new Date(nowMs - fixture.minutesAgo * 60 * 1000).toISOString();
      const result = this.ingestTelemetry(fixture.payload, receivedAtIso);
      if (result.duplicate) {
        duplicates += 1;
      } else {
        inserted += 1;
      }
    }

    return { inserted, duplicates };
  }

  resetSimulatedData(deviceId?: string): { deletedReadings: number; deletedEvents: number } {
    this.db.exec('BEGIN IMMEDIATE');
    try {
      let deletedReadings = 0;
      let deletedEvents = 0;

      if (deviceId) {
        deletedEvents = Number(
          this.db
            .prepare('DELETE FROM events WHERE device_id = ? AND is_simulated = 1')
            .run(deviceId).changes,
        );
        deletedReadings = Number(
          this.db
            .prepare('DELETE FROM readings WHERE device_id = ? AND is_simulated = 1')
            .run(deviceId).changes,
        );
        this.db
          .prepare("DELETE FROM devices WHERE device_id = ? AND data_source = 'simulated'")
          .run(deviceId);
      } else {
        deletedEvents = Number(
          this.db.prepare('DELETE FROM events WHERE is_simulated = 1').run().changes,
        );
        deletedReadings = Number(
          this.db.prepare('DELETE FROM readings WHERE is_simulated = 1').run().changes,
        );
        this.db.prepare("DELETE FROM devices WHERE data_source = 'simulated'").run();
      }

      this.db.exec('COMMIT');
      return { deletedReadings, deletedEvents };
    } catch (error) {
      this.db.exec('ROLLBACK');
      throw error;
    }
  }
}
