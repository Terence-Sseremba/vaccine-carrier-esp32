from __future__ import annotations

import math
from dataclasses import dataclass
from datetime import datetime, timezone

from backend.app.core.config import (
    DEFAULT_STALE_THRESHOLD_SECONDS,
    NOMINAL_TEMP_MAX_C,
    NOMINAL_TEMP_MIN_C,
)

# Mirrors firmware/include/logic.h DS18B20 fault sentinels:
# - <= -126.0 C (DS18B20 disconnect -127.0 C)
# - == 85.0 C (DS18B20 power-on reset / unfinished conversion sentinel)
DS18B20_DISCONNECT_MAX_C = -126.0
DS18B20_POWERON_SENTINEL_C = 85.0


def utc_now_iso(now_ms: int | None = None) -> str:
    dt = (
        datetime.fromtimestamp(now_ms / 1000.0, tz=timezone.utc)
        if now_ms is not None
        else datetime.now(tz=timezone.utc)
    )
    return dt.isoformat(timespec="milliseconds").replace("+00:00", "Z")


def parse_iso_to_ms(iso_str: str) -> int | None:
    try:
        cleaned = iso_str.strip()
        if cleaned.endswith("Z"):
            cleaned = cleaned[:-1] + "+00:00"
        dt = datetime.fromisoformat(cleaned)
        if dt.tzinfo is None:
            dt = dt.replace(tzinfo=timezone.utc)
        return int(dt.timestamp() * 1000)
    except ValueError:
        return None


def is_ds18b20_fault_value(temperature_c: float | None) -> bool:
    if temperature_c is None or not math.isfinite(temperature_c):
        return True
    return temperature_c <= DS18B20_DISCONNECT_MAX_C or temperature_c == DS18B20_POWERON_SENTINEL_C


def normalize_reading_temperature(
    sensor_valid: bool,
    temperature_c: float | None,
    raw_temperature_c: float | None,
    data_source: str,
) -> tuple[bool, float | None, float | None]:
    """Normalize sensor reading, honoring firmware/include/logic.h fault rules for physical devices."""
    if not sensor_valid or temperature_c is None or not math.isfinite(temperature_c):
        fallback_raw = raw_temperature_c if raw_temperature_c is not None else temperature_c
        if fallback_raw is not None and not math.isfinite(fallback_raw):
            fallback_raw = None
        return False, None, fallback_raw

    if data_source == "device" and is_ds18b20_fault_value(temperature_c):
        return False, None, raw_temperature_c if raw_temperature_c is not None else temperature_c

    return True, float(temperature_c), raw_temperature_c


def evaluate_reading_state(sensor_valid: bool, temperature_c: float | None) -> str:
    """Classify a single reading without staleness (nominal range: 2.0-8.0 C inclusive)."""
    if not sensor_valid or temperature_c is None or not math.isfinite(temperature_c):
        return "invalid_sensor"
    if temperature_c < NOMINAL_TEMP_MIN_C:
        return "low_alert"
    if temperature_c > NOMINAL_TEMP_MAX_C:
        return "high_alert"
    return "normal"


@dataclass(frozen=True)
class OperationalEvaluation:
    operational_state: str
    is_stale: bool
    age_seconds: int | None


def evaluate_operational_state(
    latest_reading_state: str | None,
    last_received_at_iso: str | None,
    now_ms: int | None = None,
    stale_threshold_seconds: int = DEFAULT_STALE_THRESHOLD_SECONDS,
) -> OperationalEvaluation:
    """Evaluate live operational state.

    CRITICAL SAFETY RULE: Staleness always overrides any prior safe/normal state
    so an old reading is never presented as a current safe reading.
    """
    if not latest_reading_state or not last_received_at_iso:
        return OperationalEvaluation(operational_state="no_data", is_stale=False, age_seconds=None)

    received_ms = parse_iso_to_ms(last_received_at_iso)
    if received_ms is None:
        return OperationalEvaluation(operational_state="stale", is_stale=True, age_seconds=None)

    current_ms = (
        now_ms if now_ms is not None else int(datetime.now(tz=timezone.utc).timestamp() * 1000)
    )
    age_seconds = max(0, (current_ms - received_ms) // 1000)
    is_stale = age_seconds > stale_threshold_seconds

    return OperationalEvaluation(
        operational_state="stale" if is_stale else latest_reading_state,
        is_stale=is_stale,
        age_seconds=age_seconds,
    )
