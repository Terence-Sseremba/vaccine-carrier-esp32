from __future__ import annotations

from fastapi import APIRouter, Depends, HTTPException, Query, status

from backend.app.api.deps import get_now_ms, get_store
from backend.app.db.store import TelemetryStore
from backend.app.domain.state import utc_now_iso

ALLOWED_READING_STATES = {"normal", "low_alert", "high_alert", "invalid_sensor"}
ALLOWED_DATA_SOURCES = {"simulated", "device"}

router = APIRouter(tags=["readings"])


@router.get("/readings")
def list_readings(
    device_id: str | None = Query(default=None),
    state: str | None = Query(default=None),
    sensor_valid: str | None = Query(default=None),
    boot_session_id: str | None = Query(default=None),
    data_source: str | None = Query(default=None),
    from_iso: str | None = Query(default=None, alias="from"),
    to_iso: str | None = Query(default=None, alias="to"),
    sort: str = Query(default="newest"),
    limit: int = Query(default=50, ge=1, le=500),
    offset: int = Query(default=0, ge=0, le=100_000),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    states: list[str] | None = None
    if state and state.strip():
        requested = [s.strip() for s in state.split(",") if s.strip()]
        invalid = [s for s in requested if s not in ALLOWED_READING_STATES]
        if invalid:
            raise HTTPException(
                status_code=status.HTTP_400_BAD_REQUEST,
                detail={
                    "error": "invalid_query",
                    "message": (
                        f"Invalid state filter: {', '.join(invalid)}. "
                        f"Allowed: {', '.join(sorted(ALLOWED_READING_STATES))}"
                    ),
                },
            )
        states = requested

    parsed_sensor_valid: bool | None = None
    if sensor_valid is not None and sensor_valid != "":
        if sensor_valid == "true":
            parsed_sensor_valid = True
        elif sensor_valid == "false":
            parsed_sensor_valid = False
        else:
            raise HTTPException(
                status_code=status.HTTP_400_BAD_REQUEST,
                detail={
                    "error": "invalid_query",
                    "message": 'sensor_valid must be "true" or "false".',
                },
            )

    parsed_source: str | None = None
    if data_source and data_source.strip():
        raw = data_source.strip()
        if raw not in ALLOWED_DATA_SOURCES:
            raise HTTPException(
                status_code=status.HTTP_400_BAD_REQUEST,
                detail={"error": "invalid_query", "message": f"Invalid data_source filter: {raw}."},
            )
        parsed_source = raw

    items, total = store.query_readings(
        device_id=device_id.strip() if device_id and device_id.strip() else None,
        states=states,
        sensor_valid=parsed_sensor_valid,
        boot_session_id=(
            boot_session_id.strip() if boot_session_id and boot_session_id.strip() else None
        ),
        data_source=parsed_source,
        from_iso=from_iso.strip() if from_iso and from_iso.strip() else None,
        to_iso=to_iso.strip() if to_iso and to_iso.strip() else None,
        sort="oldest" if sort == "oldest" else "newest",
        limit=limit,
        offset=offset,
    )
    return {
        "items": items,
        "total": total,
        "limit": limit,
        "offset": offset,
        "server_time": utc_now_iso(now_ms),
    }
