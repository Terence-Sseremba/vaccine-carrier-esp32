from __future__ import annotations

import sqlite3
import threading
from pathlib import Path
from typing import Any

from backend.app.core.config import (
    API_CONTRACT_VERSION,
    DEFAULT_STALE_THRESHOLD_SECONDS,
    NOMINAL_TEMP_MAX_C,
    NOMINAL_TEMP_MIN_C,
)
from backend.app.core.security import hash_secret
from backend.app.domain.firmware_csv import parse_firmware_temperature_csv
from backend.app.domain.fixtures import get_seed_fixtures, resolve_display_name
from backend.app.domain.state import (
    evaluate_operational_state,
    evaluate_reading_state,
    normalize_reading_temperature,
    parse_iso_to_ms,
    utc_now_iso,
)


def _map_reading_row(row: sqlite3.Row) -> dict[str, Any]:
    return {
        "id": int(row["id"]),
        "device_id": row["device_id"],
        "boot_session_id": row["boot_session_id"],
        "sequence_number": int(row["sequence_number"]),
        "device_uptime_seconds": int(row["device_uptime_seconds"]),
        "sensor_valid": bool(row["sensor_valid"]),
        "temperature_c": float(row["temperature_c"]) if row["temperature_c"] is not None else None,
        "raw_temperature_c": (
            float(row["raw_temperature_c"]) if row["raw_temperature_c"] is not None else None
        ),
        "event_type": row["event_type"],
        "reading_state": row["reading_state"],
        "data_source": row["data_source"],
        "is_simulated": bool(row["is_simulated"]),
        "notes": row["notes"],
        "received_at": row["received_at"],
    }


def _map_event_row(row: sqlite3.Row) -> dict[str, Any]:
    return {
        "id": int(row["id"]),
        "device_id": row["device_id"],
        "reading_id": int(row["reading_id"]) if row["reading_id"] is not None else None,
        "boot_session_id": row["boot_session_id"],
        "sequence_number": (
            int(row["sequence_number"]) if row["sequence_number"] is not None else None
        ),
        "event_type": row["event_type"],
        "severity": row["severity"],
        "previous_state": row["previous_state"],
        "new_state": row["new_state"],
        "message": row["message"],
        "data_source": row["data_source"],
        "is_simulated": bool(row["is_simulated"]),
        "created_at": row["created_at"],
    }


class TelemetryStore:
    def __init__(
        self,
        database_path: str,
        stale_threshold_seconds: int = DEFAULT_STALE_THRESHOLD_SECONDS,
    ) -> None:
        self.database_path = database_path
        self.stale_threshold_seconds = stale_threshold_seconds
        self._lock = threading.RLock()

        if database_path != ":memory:":
            Path(database_path).parent.mkdir(parents=True, exist_ok=True)

        self._conn = sqlite3.connect(database_path, check_same_thread=False)
        self._conn.row_factory = sqlite3.Row
        self._conn.execute("PRAGMA foreign_keys = ON;")
        if database_path != ":memory:":
            self._conn.execute("PRAGMA journal_mode = WAL;")
        self._init_schema()

    def _init_schema(self) -> None:
        with self._lock:
            self._conn.executescript(
                """
                CREATE TABLE IF NOT EXISTS devices (
                  device_id TEXT PRIMARY KEY,
                  display_name TEXT NOT NULL,
                  data_source TEXT NOT NULL DEFAULT 'simulated',
                  created_at TEXT NOT NULL,
                  last_received_at TEXT
                );

                CREATE TABLE IF NOT EXISTS device_credentials (
                  device_id TEXT PRIMARY KEY,
                  api_key_hash TEXT NOT NULL,
                  hmac_secret TEXT,
                  ssh_public_key TEXT,
                  label TEXT,
                  is_active INTEGER NOT NULL DEFAULT 1,
                  created_at TEXT NOT NULL,
                  rotated_at TEXT NOT NULL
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
                CREATE INDEX IF NOT EXISTS idx_device_credentials_hash
                  ON device_credentials(api_key_hash);
                """
            )
            self._conn.commit()

    def ping(self) -> bool:
        with self._lock:
            row = self._conn.execute("SELECT 1 AS ok").fetchone()
            return bool(row and row["ok"] == 1)

    def close(self) -> None:
        with self._lock:
            self._conn.close()

    def count_all_readings(self) -> int:
        with self._lock:
            row = self._conn.execute("SELECT COUNT(*) AS count FROM readings").fetchone()
            return int(row["count"])

    # ------------------------------------------------------------------
    # Device Credentials (Per-device API key hash, HMAC secret, Ed25519 public key)
    # ------------------------------------------------------------------

    def upsert_device_credential(
        self,
        device_id: str,
        api_key_hash: str,
        hmac_secret: str | None = None,
        ssh_public_key: str | None = None,
        label: str | None = None,
        now_iso: str | None = None,
    ) -> dict[str, Any]:
        ts = now_iso or utc_now_iso()
        with self._lock:
            self._conn.execute(
                """
                INSERT INTO device_credentials (
                  device_id, api_key_hash, hmac_secret, ssh_public_key,
                  label, is_active, created_at, rotated_at
                ) VALUES (?, ?, ?, ?, ?, 1, ?, ?)
                ON CONFLICT(device_id) DO UPDATE SET
                  api_key_hash = excluded.api_key_hash,
                  hmac_secret = COALESCE(excluded.hmac_secret, device_credentials.hmac_secret),
                  ssh_public_key = COALESCE(
                    excluded.ssh_public_key, device_credentials.ssh_public_key
                  ),
                  label = COALESCE(excluded.label, device_credentials.label),
                  is_active = 1,
                  rotated_at = excluded.rotated_at
                """,
                (device_id, api_key_hash, hmac_secret, ssh_public_key, label, ts, ts),
            )
            self._conn.commit()
            row = self._conn.execute(
                "SELECT * FROM device_credentials WHERE device_id = ?", (device_id,)
            ).fetchone()
            return self._map_credential_public(row)

    def get_device_credential_record(self, device_id: str) -> dict[str, Any] | None:
        """Internal lookup including secret fields for signature verification."""
        with self._lock:
            row = self._conn.execute(
                "SELECT * FROM device_credentials WHERE device_id = ? AND is_active = 1",
                (device_id,),
            ).fetchone()
            return dict(row) if row else None

    def find_device_by_api_key(self, raw_api_key: str) -> str | None:
        digest = hash_secret(raw_api_key)
        with self._lock:
            row = self._conn.execute(
                "SELECT device_id FROM device_credentials WHERE api_key_hash = ? AND is_active = 1",
                (digest,),
            ).fetchone()
            return str(row["device_id"]) if row else None

    def list_device_credentials(self) -> list[dict[str, Any]]:
        with self._lock:
            rows = self._conn.execute(
                "SELECT * FROM device_credentials ORDER BY device_id ASC"
            ).fetchall()
            return [self._map_credential_public(r) for r in rows]

    def revoke_device_credential(self, device_id: str) -> bool:
        with self._lock:
            cur = self._conn.execute(
                "UPDATE device_credentials SET is_active = 0 WHERE device_id = ?",
                (device_id,),
            )
            self._conn.commit()
            return cur.rowcount > 0

    @staticmethod
    def _map_credential_public(row: sqlite3.Row) -> dict[str, Any]:
        return {
            "device_id": row["device_id"],
            "label": row["label"],
            "is_active": bool(row["is_active"]),
            "has_api_key": bool(row["api_key_hash"]),
            "has_hmac_secret": bool(row["hmac_secret"]),
            "has_ssh_public_key": bool(row["ssh_public_key"]),
            "ssh_public_key": row["ssh_public_key"],
            "created_at": row["created_at"],
            "rotated_at": row["rotated_at"],
        }

    # ------------------------------------------------------------------
    # Telemetry Ingestion (Single, Batch, and Firmware CSV)
    # ------------------------------------------------------------------

    def ingest_telemetry(
        self,
        payload: dict[str, Any],
        received_at_iso: str | None = None,
    ) -> dict[str, Any]:
        received_iso = received_at_iso or utc_now_iso()
        device_id = payload["device_id"]
        boot_session_id = payload["boot_session_id"]
        sequence_number = int(payload["sequence_number"])

        with self._lock:
            existing = self._conn.execute(
                """
                SELECT * FROM readings
                WHERE device_id = ? AND boot_session_id = ? AND sequence_number = ?
                """,
                (device_id, boot_session_id, sequence_number),
            ).fetchone()

            if existing:
                return {
                    "status": "duplicate",
                    "duplicate": True,
                    "contract_version": API_CONTRACT_VERSION,
                    "reading": _map_reading_row(existing),
                    "generated_events": [],
                }

            data_source = payload.get("data_source") or "simulated"
            is_simulated = 1 if data_source == "simulated" else 0
            norm_valid, stored_temp, raw_temp = normalize_reading_temperature(
                sensor_valid=bool(payload["sensor_valid"]),
                temperature_c=payload.get("temperature_c"),
                raw_temperature_c=payload.get("raw_temperature_c"),
                data_source=data_source,
            )
            reading_state = evaluate_reading_state(norm_valid, stored_temp)

            try:
                self._conn.execute("BEGIN IMMEDIATE")
                self._conn.execute(
                    """
                    INSERT INTO devices (
                      device_id, display_name, data_source, created_at, last_received_at
                    )
                    VALUES (?, ?, ?, ?, ?)
                    ON CONFLICT(device_id) DO UPDATE SET
                      last_received_at = CASE
                        WHEN devices.last_received_at IS NULL
                          OR excluded.last_received_at >= devices.last_received_at
                        THEN excluded.last_received_at
                        ELSE devices.last_received_at
                      END
                    """,
                    (
                        device_id,
                        resolve_display_name(device_id),
                        data_source,
                        received_iso,
                        received_iso,
                    ),
                )

                prev_row = self._conn.execute(
                    """
                    SELECT * FROM readings
                    WHERE device_id = ?
                    ORDER BY received_at DESC, id DESC
                    LIMIT 1
                    """,
                    (device_id,),
                ).fetchone()

                cur = self._conn.execute(
                    """
                    INSERT INTO readings (
                      device_id, boot_session_id, sequence_number, device_uptime_seconds,
                      sensor_valid, temperature_c, raw_temperature_c, event_type,
                      reading_state, data_source, is_simulated, notes, received_at
                    ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                    """,
                    (
                        device_id,
                        boot_session_id,
                        sequence_number,
                        int(payload["device_uptime_seconds"]),
                        1 if norm_valid else 0,
                        stored_temp,
                        raw_temp,
                        payload["event_type"],
                        reading_state,
                        data_source,
                        is_simulated,
                        payload.get("notes"),
                        received_iso,
                    ),
                )

                inserted_row = self._conn.execute(
                    "SELECT * FROM readings WHERE id = ?", (cur.lastrowid,)
                ).fetchone()
                reading = _map_reading_row(inserted_row)
                previous_reading = _map_reading_row(prev_row) if prev_row else None
                generated_events = self._derive_and_insert_events(reading, previous_reading)

                self._conn.commit()
                return {
                    "status": "accepted",
                    "duplicate": False,
                    "contract_version": API_CONTRACT_VERSION,
                    "reading": reading,
                    "generated_events": generated_events,
                }
            except Exception:
                self._conn.rollback()
                raise

    def ingest_batch(
        self,
        records: list[dict[str, Any]],
        received_at_iso: str | None = None,
    ) -> dict[str, Any]:
        ts = received_at_iso or utc_now_iso()
        accepted = 0
        duplicates = 0
        results: list[dict[str, Any]] = []
        for record in records:
            res = self.ingest_telemetry(record, received_at_iso=ts)
            if res["duplicate"]:
                duplicates += 1
            else:
                accepted += 1
            results.append(res)
        return {
            "status": "processed",
            "contract_version": API_CONTRACT_VERSION,
            "total": len(records),
            "accepted": accepted,
            "duplicates": duplicates,
            "results": results,
        }

    def ingest_firmware_csv(
        self,
        device_id: str,
        csv_text: str,
        received_at_iso: str | None = None,
    ) -> dict[str, Any]:
        parsed_rows = parse_firmware_temperature_csv(device_id, csv_text)
        return self.ingest_batch(
            [row.payload for row in parsed_rows], received_at_iso=received_at_iso
        )

    def _derive_and_insert_events(
        self,
        reading: dict[str, Any],
        previous_reading: dict[str, Any] | None,
    ) -> list[dict[str, Any]]:
        events_to_create: list[dict[str, Any]] = []
        prev_state = previous_reading["reading_state"] if previous_reading else None

        if previous_reading:
            curr_ms = parse_iso_to_ms(reading["received_at"])
            prev_ms = parse_iso_to_ms(previous_reading["received_at"])
            if curr_ms is not None and prev_ms is not None:
                gap_seconds = (curr_ms - prev_ms) // 1000
                if gap_seconds > self.stale_threshold_seconds:
                    gap_minutes = round(gap_seconds / 60)
                    events_to_create.append(
                        {
                            "event_type": "reconnected",
                            "severity": "info",
                            "previous_state": "stale",
                            "new_state": reading["reading_state"],
                            "message": (
                                f"Telemetry resumed after {gap_minutes}m silence gap "
                                f"(Seq #{reading['sequence_number']:04d})."
                            ),
                        }
                    )

        if reading["event_type"] == "boot":
            events_to_create.append(
                {
                    "event_type": "boot",
                    "severity": "info",
                    "previous_state": prev_state,
                    "new_state": reading["reading_state"],
                    "message": (
                        f"New boot session {reading['boot_session_id']} started "
                        f"(uptime {reading['device_uptime_seconds']}s)."
                    ),
                }
            )

        state = reading["reading_state"]
        temp = reading["temperature_c"]
        if state == "invalid_sensor":
            raw_note = (
                f" Raw value {reading['raw_temperature_c']:.1f} °C suppressed."
                if reading["raw_temperature_c"] is not None
                else ""
            )
            events_to_create.append(
                {
                    "event_type": "sensor_fault",
                    "severity": "critical",
                    "previous_state": prev_state,
                    "new_state": "invalid_sensor",
                    "message": (
                        f"Invalid sensor reading detected on {reading['device_id']}.{raw_note}"
                    ),
                }
            )
        elif state == "low_alert" and prev_state != "low_alert":
            events_to_create.append(
                {
                    "event_type": "alert_low",
                    "severity": "critical",
                    "previous_state": prev_state,
                    "new_state": "low_alert",
                    "message": (
                        f"Low temperature excursion: {temp:.1f} °C "
                        f"(< {NOMINAL_TEMP_MIN_C:.1f} °C freeze threshold)."
                    ),
                }
            )
        elif state == "high_alert" and prev_state != "high_alert":
            events_to_create.append(
                {
                    "event_type": "alert_high",
                    "severity": "critical",
                    "previous_state": prev_state,
                    "new_state": "high_alert",
                    "message": (
                        f"High temperature excursion: {temp:.1f} °C "
                        f"(> {NOMINAL_TEMP_MAX_C:.1f} °C upper threshold)."
                    ),
                }
            )
        elif state == "normal" and (
            (prev_state is not None and prev_state != "normal")
            or reading["event_type"] == "recovery"
        ):
            events_to_create.append(
                {
                    "event_type": "recovery",
                    "severity": "info",
                    "previous_state": prev_state,
                    "new_state": "normal",
                    "message": (
                        f"Recovered to nominal safe range ({temp:.1f} °C within 2.0–8.0 °C)."
                    ),
                }
            )

        inserted: list[dict[str, Any]] = []
        for ev in events_to_create:
            cur = self._conn.execute(
                """
                INSERT INTO events (
                  device_id, reading_id, boot_session_id, sequence_number,
                  event_type, severity, previous_state, new_state,
                  message, data_source, is_simulated, created_at
                ) VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
                """,
                (
                    reading["device_id"],
                    reading["id"],
                    reading["boot_session_id"],
                    reading["sequence_number"],
                    ev["event_type"],
                    ev["severity"],
                    ev["previous_state"],
                    ev["new_state"],
                    ev["message"],
                    reading["data_source"],
                    1 if reading["is_simulated"] else 0,
                    reading["received_at"],
                ),
            )
            ev_row = self._conn.execute(
                "SELECT * FROM events WHERE id = ?", (cur.lastrowid,)
            ).fetchone()
            inserted.append(_map_event_row(ev_row))
        return inserted

    # ------------------------------------------------------------------
    # Queries: Devices, Readings, Events
    # ------------------------------------------------------------------

    def get_device_status(
        self, device_id: str, now_ms: int | None = None
    ) -> dict[str, Any] | None:
        with self._lock:
            device = self._conn.execute(
                "SELECT * FROM devices WHERE device_id = ?", (device_id,)
            ).fetchone()
            if not device:
                return None

            latest_row = self._conn.execute(
                """
                SELECT * FROM readings
                WHERE device_id = ?
                ORDER BY received_at DESC, id DESC
                LIMIT 1
                """,
                (device_id,),
            ).fetchone()
            total_readings = int(
                self._conn.execute(
                    "SELECT COUNT(*) AS c FROM readings WHERE device_id = ?", (device_id,)
                ).fetchone()["c"]
            )
            total_events = int(
                self._conn.execute(
                    "SELECT COUNT(*) AS c FROM events WHERE device_id = ?", (device_id,)
                ).fetchone()["c"]
            )

            latest = _map_reading_row(latest_row) if latest_row else None
            ev = evaluate_operational_state(
                latest_reading_state=latest["reading_state"] if latest else None,
                last_received_at_iso=latest["received_at"] if latest else None,
                now_ms=now_ms,
                stale_threshold_seconds=self.stale_threshold_seconds,
            )
            return {
                "device_id": device["device_id"],
                "display_name": device["display_name"],
                "data_source": device["data_source"],
                "is_simulated": device["data_source"] == "simulated",
                "operational_state": ev.operational_state,
                "is_stale": ev.is_stale,
                "age_seconds": ev.age_seconds,
                "server_time": utc_now_iso(now_ms),
                "stale_threshold_seconds": self.stale_threshold_seconds,
                "nominal_range_c": {"min": NOMINAL_TEMP_MIN_C, "max": NOMINAL_TEMP_MAX_C},
                "latest_reading": latest,
                "total_readings": total_readings,
                "total_events": total_events,
            }

    def list_devices(self, now_ms: int | None = None) -> list[dict[str, Any]]:
        with self._lock:
            rows = self._conn.execute(
                "SELECT device_id FROM devices ORDER BY device_id ASC"
            ).fetchall()
            summaries = []
            for row in rows:
                status = self.get_device_status(row["device_id"], now_ms=now_ms)
                if status:
                    summaries.append(status)
            return summaries

    def query_readings(
        self,
        *,
        device_id: str | None = None,
        states: list[str] | None = None,
        sensor_valid: bool | None = None,
        boot_session_id: str | None = None,
        data_source: str | None = None,
        from_iso: str | None = None,
        to_iso: str | None = None,
        sort: str = "newest",
        limit: int = 50,
        offset: int = 0,
    ) -> tuple[list[dict[str, Any]], int]:
        where: list[str] = []
        params: list[Any] = []
        if device_id:
            where.append("device_id = ?")
            params.append(device_id)
        if states:
            placeholders = ", ".join("?" for _ in states)
            where.append(f"reading_state IN ({placeholders})")
            params.extend(states)
        if sensor_valid is not None:
            where.append("sensor_valid = ?")
            params.append(1 if sensor_valid else 0)
        if boot_session_id:
            where.append("boot_session_id = ?")
            params.append(boot_session_id)
        if data_source:
            where.append("data_source = ?")
            params.append(data_source)
        if from_iso:
            where.append("received_at >= ?")
            params.append(from_iso)
        if to_iso:
            where.append("received_at <= ?")
            params.append(to_iso)

        where_sql = f"WHERE {' AND '.join(where)}" if where else ""
        order_sql = (
            "ORDER BY received_at ASC, id ASC"
            if sort == "oldest"
            else "ORDER BY received_at DESC, id DESC"
        )
        safe_limit = min(500, max(1, limit))
        safe_offset = max(0, offset)

        with self._lock:
            total = int(
                self._conn.execute(
                    f"SELECT COUNT(*) AS count FROM readings {where_sql}", params
                ).fetchone()["count"]
            )
            rows = self._conn.execute(
                f"SELECT * FROM readings {where_sql} {order_sql} LIMIT ? OFFSET ?",
                [*params, safe_limit, safe_offset],
            ).fetchall()
            return [_map_reading_row(r) for r in rows], total

    def query_events(
        self,
        *,
        device_id: str | None = None,
        event_types: list[str] | None = None,
        severity: str | None = None,
        boot_session_id: str | None = None,
        sort: str = "newest",
        limit: int = 50,
        offset: int = 0,
    ) -> tuple[list[dict[str, Any]], int]:
        where: list[str] = []
        params: list[Any] = []
        if device_id:
            where.append("device_id = ?")
            params.append(device_id)
        if event_types:
            placeholders = ", ".join("?" for _ in event_types)
            where.append(f"event_type IN ({placeholders})")
            params.extend(event_types)
        if severity:
            where.append("severity = ?")
            params.append(severity)
        if boot_session_id:
            where.append("boot_session_id = ?")
            params.append(boot_session_id)

        where_sql = f"WHERE {' AND '.join(where)}" if where else ""
        order_sql = (
            "ORDER BY created_at ASC, id ASC"
            if sort == "oldest"
            else "ORDER BY created_at DESC, id DESC"
        )
        safe_limit = min(500, max(1, limit))
        safe_offset = max(0, offset)

        with self._lock:
            total = int(
                self._conn.execute(
                    f"SELECT COUNT(*) AS count FROM events {where_sql}", params
                ).fetchone()["count"]
            )
            rows = self._conn.execute(
                f"SELECT * FROM events {where_sql} {order_sql} LIMIT ? OFFSET ?",
                [*params, safe_limit, safe_offset],
            ).fetchall()
            return [_map_event_row(r) for r in rows], total

    # ------------------------------------------------------------------
    # Simulator Helpers (Milestone 1 Prototype)
    # ------------------------------------------------------------------

    def simulate_stale_device(
        self,
        device_id: str,
        minutes_ago: int = 18,
        now_ms: int | None = None,
    ) -> dict[str, Any] | None:
        current_ms = (
            now_ms if now_ms is not None else parse_iso_to_ms(utc_now_iso()) or 0
        )
        with self._lock:
            latest_row = self._conn.execute(
                """
                SELECT * FROM readings
                WHERE device_id = ? AND is_simulated = 1
                ORDER BY received_at DESC, id DESC
                LIMIT 1
                """,
                (device_id,),
            ).fetchone()
            if not latest_row:
                return None

            aged_ms = current_ms - minutes_ago * 60 * 1000
            aged_iso = utc_now_iso(aged_ms)
            now_iso = utc_now_iso(current_ms)
            latest_ms = parse_iso_to_ms(latest_row["received_at"]) or current_ms
            shift_ms = max(0, latest_ms - aged_ms)

            try:
                self._conn.execute("BEGIN IMMEDIATE")
                sim_rows = self._conn.execute(
                    "SELECT id, received_at FROM readings WHERE device_id = ? AND is_simulated = 1",
                    (device_id,),
                ).fetchall()
                for row in sim_rows:
                    row_ms = parse_iso_to_ms(row["received_at"]) or current_ms
                    self._conn.execute(
                        "UPDATE readings SET received_at = ? WHERE id = ?",
                        (utc_now_iso(row_ms - shift_ms), row["id"]),
                    )

                self._conn.execute(
                    "UPDATE devices SET last_received_at = ? WHERE device_id = ?",
                    (aged_iso, device_id),
                )

                cur = self._conn.execute(
                    """
                    INSERT INTO events (
                      device_id, reading_id, boot_session_id, sequence_number,
                      event_type, severity, previous_state, new_state,
                      message, data_source, is_simulated, created_at
                    ) VALUES (
                      ?, ?, ?, ?, 'stale_detected', 'warning', ?, 'stale', ?, 'simulated', 1, ?
                    )
                    """,
                    (
                        device_id,
                        latest_row["id"],
                        latest_row["boot_session_id"],
                        latest_row["sequence_number"],
                        latest_row["reading_state"],
                        (
                            f"Simulated connectivity loss: last packet aged to {minutes_ago}m ago "
                            f"(exceeds {round(self.stale_threshold_seconds / 60)}m "
                            "freshness threshold)."
                        ),
                        now_iso,
                    ),
                )
                ev_row = self._conn.execute(
                    "SELECT * FROM events WHERE id = ?", (cur.lastrowid,)
                ).fetchone()
                self._conn.commit()
            except Exception:
                self._conn.rollback()
                raise

            status = self.get_device_status(device_id, now_ms=current_ms)
            if not status:
                return None
            return {"status": status, "event": _map_event_row(ev_row)}

    def seed_simulated_fixtures(self, now_ms: int | None = None) -> dict[str, int]:
        current_ms = (
            now_ms if now_ms is not None else parse_iso_to_ms(utc_now_iso()) or 0
        )
        inserted = 0
        duplicates = 0
        for entry in get_seed_fixtures():
            ts = utc_now_iso(current_ms - entry.minutes_ago * 60 * 1000)
            res = self.ingest_telemetry(entry.payload, received_at_iso=ts)
            if res["duplicate"]:
                duplicates += 1
            else:
                inserted += 1
        return {"inserted": inserted, "duplicates": duplicates}

    def reset_simulated_data(self, device_id: str | None = None) -> dict[str, int]:
        with self._lock:
            try:
                self._conn.execute("BEGIN IMMEDIATE")
                if device_id:
                    ev_cur = self._conn.execute(
                        "DELETE FROM events WHERE device_id = ? AND is_simulated = 1",
                        (device_id,),
                    )
                    rd_cur = self._conn.execute(
                        "DELETE FROM readings WHERE device_id = ? AND is_simulated = 1",
                        (device_id,),
                    )
                    self._conn.execute(
                        "DELETE FROM devices WHERE device_id = ? AND data_source = 'simulated'",
                        (device_id,),
                    )
                else:
                    ev_cur = self._conn.execute("DELETE FROM events WHERE is_simulated = 1")
                    rd_cur = self._conn.execute("DELETE FROM readings WHERE is_simulated = 1")
                    self._conn.execute("DELETE FROM devices WHERE data_source = 'simulated'")
                self._conn.commit()
                return {
                    "deleted_readings": rd_cur.rowcount,
                    "deleted_events": ev_cur.rowcount,
                }
            except Exception:
                self._conn.rollback()
                raise
