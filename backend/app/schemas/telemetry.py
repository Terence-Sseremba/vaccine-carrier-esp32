from __future__ import annotations

import math
import re
from typing import Literal

from pydantic import BaseModel, ConfigDict, Field, field_validator, model_validator

from backend.app.core.config import SENSOR_PHYSICAL_MAX_C, SENSOR_PHYSICAL_MIN_C

IDENTIFIER_RE = re.compile(r"^[A-Za-z0-9_-]{3,64}$")

DataSource = Literal["simulated", "device"]
IngestEventType = Literal[
    "periodic_reading",
    "alert_low",
    "alert_high",
    "sensor_fault",
    "recovery",
    "boot",
    "heartbeat",
]
SystemEventType = Literal[
    "alert_low",
    "alert_high",
    "sensor_fault",
    "recovery",
    "stale_detected",
    "reconnected",
    "boot",
]
ReadingState = Literal["normal", "low_alert", "high_alert", "invalid_sensor"]
OperationalState = Literal["normal", "low_alert", "high_alert", "invalid_sensor", "stale"]
EventSeverity = Literal["info", "warning", "critical"]


class TelemetryIngestPayload(BaseModel):
    """Strict v1 telemetry contract (docs/api-contract-v1.md). Unknown fields rejected."""

    model_config = ConfigDict(extra="forbid", str_strip_whitespace=True)

    device_id: str = Field(..., min_length=3, max_length=64)
    boot_session_id: str = Field(..., min_length=3, max_length=64)
    sequence_number: int = Field(..., ge=0, le=2_147_483_647)
    device_uptime_seconds: int = Field(..., ge=0)
    sensor_valid: bool
    temperature_c: float | None = None
    raw_temperature_c: float | None = None
    event_type: IngestEventType
    data_source: DataSource = "simulated"
    notes: str | None = Field(default=None, max_length=280)

    @field_validator("device_id", "boot_session_id")
    @classmethod
    def _validate_identifier(cls, value: str) -> str:
        if not IDENTIFIER_RE.match(value):
            raise ValueError(
                "must be 3-64 characters using only letters, numbers, hyphens, or underscores"
            )
        return value

    @field_validator("temperature_c", "raw_temperature_c")
    @classmethod
    def _validate_finite(cls, value: float | None) -> float | None:
        if value is not None and not math.isfinite(value):
            raise ValueError("must be a finite number")
        return value

    @model_validator(mode="after")
    def _validate_sensor_range(self) -> TelemetryIngestPayload:
        if self.sensor_valid:
            if self.temperature_c is None:
                raise ValueError("temperature_c is required when sensor_valid is true")
            if not (SENSOR_PHYSICAL_MIN_C <= self.temperature_c <= SENSOR_PHYSICAL_MAX_C):
                raise ValueError(
                    f"temperature_c must be between {SENSOR_PHYSICAL_MIN_C} "
                    f"and {SENSOR_PHYSICAL_MAX_C} °C when sensor_valid is true"
                )
        return self


class TelemetryBatchPayload(BaseModel):
    """Batch upload for offline SD-buffered ESP32 readings (up to 50 records per request)."""

    model_config = ConfigDict(extra="forbid")

    records: list[TelemetryIngestPayload] = Field(..., min_length=1, max_length=50)


class FirmwareCsvIngestPayload(BaseModel):
    """Ingest raw temperature CSV rows matching firmware/include/logging_core.h."""

    model_config = ConfigDict(extra="forbid", str_strip_whitespace=True)

    device_id: str = Field(..., min_length=3, max_length=64)
    csv_text: str = Field(..., min_length=10, max_length=131_072)

    @field_validator("device_id")
    @classmethod
    def _validate_device_id(cls, value: str) -> str:
        if not IDENTIFIER_RE.match(value):
            raise ValueError(
                "device_id must be 3-64 characters using only letters, numbers, "
                "hyphens, or underscores"
            )
        return value


class StaleTriggerPayload(BaseModel):
    model_config = ConfigDict(extra="forbid", str_strip_whitespace=True)

    device_id: str = Field(..., min_length=3, max_length=64)
    minutes_ago: int = Field(default=18, ge=6, le=1440)


class ResetTriggerPayload(BaseModel):
    model_config = ConfigDict(extra="forbid", str_strip_whitespace=True)

    device_id: str | None = Field(default=None, min_length=3, max_length=64)
