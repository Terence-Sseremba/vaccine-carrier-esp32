from __future__ import annotations

from fastapi import APIRouter, Depends, HTTPException, Response, status

from backend.app.api.deps import (
    enforce_device_binding,
    get_now_ms,
    get_store,
    require_ingest_auth,
)
from backend.app.core.security import AuthContext
from backend.app.db.store import TelemetryStore
from backend.app.domain.state import utc_now_iso
from backend.app.schemas.telemetry import (
    FirmwareCsvIngestPayload,
    TelemetryBatchPayload,
    TelemetryIngestPayload,
)

router = APIRouter(tags=["telemetry"])


@router.post("/telemetry")
def ingest_telemetry(
    payload: TelemetryIngestPayload,
    response: Response,
    auth: AuthContext = Depends(require_ingest_auth),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    enforce_device_binding(auth, payload.device_id)
    result = store.ingest_telemetry(payload.model_dump(), received_at_iso=utc_now_iso(now_ms))
    response.status_code = status.HTTP_200_OK if result["duplicate"] else status.HTTP_201_CREATED
    return result


@router.post("/telemetry/batch", status_code=status.HTTP_201_CREATED)
def ingest_telemetry_batch(
    payload: TelemetryBatchPayload,
    auth: AuthContext = Depends(require_ingest_auth),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    for record in payload.records:
        enforce_device_binding(auth, record.device_id)
    return store.ingest_batch(
        [r.model_dump() for r in payload.records],
        received_at_iso=utc_now_iso(now_ms),
    )


@router.post("/firmware/csv", status_code=status.HTTP_201_CREATED)
def ingest_firmware_csv(
    payload: FirmwareCsvIngestPayload,
    auth: AuthContext = Depends(require_ingest_auth),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    """Ingest SD/FatFs temperature CSV logs produced by firmware/include/logging_core.h."""
    enforce_device_binding(auth, payload.device_id)
    try:
        return store.ingest_firmware_csv(
            device_id=payload.device_id,
            csv_text=payload.csv_text,
            received_at_iso=utc_now_iso(now_ms),
        )
    except ValueError as exc:
        raise HTTPException(
            status_code=status.HTTP_400_BAD_REQUEST,
            detail={
                "error": "validation_error",
                "message": str(exc),
            },
        ) from exc
