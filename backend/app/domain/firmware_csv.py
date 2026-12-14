from __future__ import annotations

import csv
import io
from dataclasses import dataclass

# Exact headers defined in firmware/include/logging_core.h
TEMPERATURE_CSV_HEADER = ["boot_id", "sequence", "uptime_ms", "temperature_c", "status", "valid"]
EVENT_CSV_HEADER = ["boot_id", "sequence", "uptime_ms", "event", "details"]

STATUS_TO_EVENT_TYPE = {
    "NORMAL": "periodic_reading",
    "LOW": "alert_low",
    "HIGH": "alert_high",
    "SENSOR_ERROR": "sensor_fault",
}

FIRMWARE_EVENT_MAP = {
    "BOOT": "boot",
    "TEMPERATURE_HIGH": "alert_high",
    "TEMPERATURE_LOW": "alert_low",
    "TEMPERATURE_RECOVERED": "recovery",
    "SENSOR_ERROR": "sensor_fault",
    "SENSOR_RECOVERED": "recovery",
}


@dataclass(frozen=True)
class ParsedFirmwareRow:
    payload: dict
    row_number: int


def parse_firmware_temperature_csv(device_id: str, csv_text: str) -> list[ParsedFirmwareRow]:
    """Parse temperature CSV exported by firmware/include/logging_core.h into v1 telemetry dicts.

    Format:
        boot_id,sequence,uptime_ms,temperature_c,status,valid
        "boot-1a2b3c4d-5e6f7081",1,30000,4.60,NORMAL,1
        "boot-1a2b3c4d-5e6f7081",2,60000,,SENSOR_ERROR,0
    """
    reader = csv.reader(io.StringIO(csv_text.strip()))
    rows = list(reader)
    if not rows:
        raise ValueError("CSV payload is empty.")

    header = [col.strip() for col in rows[0]]
    if header != TEMPERATURE_CSV_HEADER:
        raise ValueError(
            f"Unexpected CSV header {header}. Expected {TEMPERATURE_CSV_HEADER} "
            "(matching firmware/include/logging_core.h TEMPERATURE_HEADER)."
        )

    parsed: list[ParsedFirmwareRow] = []
    for idx, row in enumerate(rows[1:], start=2):
        if not row or all(cell.strip() == "" for cell in row):
            continue
        if len(row) != 6:
            raise ValueError(f"Row {idx}: expected 6 columns, got {len(row)}.")

        boot_id, seq_raw, uptime_ms_raw, temp_raw, status_raw, valid_raw = (
            cell.strip() for cell in row
        )
        sequence = int(seq_raw)
        uptime_ms = int(uptime_ms_raw)
        if sequence < 0 or uptime_ms < 0:
            raise ValueError(f"Row {idx}: sequence and uptime_ms must be non-negative.")

        status_upper = status_raw.upper()
        if status_upper not in STATUS_TO_EVENT_TYPE:
            raise ValueError(f"Row {idx}: unknown firmware status '{status_raw}'.")

        if valid_raw not in {"0", "1"}:
            raise ValueError(f"Row {idx}: valid column must be '0' or '1'.")
        sensor_valid = valid_raw == "1"

        temperature_c: float | None = None
        if temp_raw != "":
            temperature_c = float(temp_raw)

        if sensor_valid and temperature_c is None:
            raise ValueError(f"Row {idx}: temperature_c is required when valid=1.")

        parsed.append(
            ParsedFirmwareRow(
                row_number=idx,
                payload={
                    "device_id": device_id,
                    "boot_session_id": boot_id,
                    "sequence_number": sequence,
                    "device_uptime_seconds": uptime_ms // 1000,
                    "sensor_valid": sensor_valid,
                    "temperature_c": temperature_c if sensor_valid else None,
                    "raw_temperature_c": temperature_c if not sensor_valid else None,
                    "event_type": STATUS_TO_EVENT_TYPE[status_upper],
                    "data_source": "device",
                    "notes": (
                        f"Ingested from ESP32 CSV log "
                        f"(uptime_ms={uptime_ms}, status={status_upper})"
                    ),
                },
            )
        )

    return parsed
