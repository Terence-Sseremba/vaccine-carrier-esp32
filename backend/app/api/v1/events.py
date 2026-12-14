from __future__ import annotations

from fastapi import APIRouter, Depends, HTTPException, Query, status

from backend.app.api.deps import get_now_ms, get_store
from backend.app.db.store import TelemetryStore
from backend.app.domain.state import utc_now_iso

ALLOWED_EVENT_TYPES = {
    "alert_low",
    "alert_high",
    "sensor_fault",
    "recovery",
    "stale_detected",
    "reconnected",
    "boot",
}
ALLOWED_SEVERITIES = {"info", "warning", "critical"}

router = APIRouter(tags=["events"])


@router.get("/events")
def list_events(
    device_id: str | None = Query(default=None),
    event_type: str | None = Query(default=None),
    severity: str | None = Query(default=None),
    boot_session_id: str | None = Query(default=None),
    sort: str = Query(default="newest"),
    limit: int = Query(default=50, ge=1, le=500),
    offset: int = Query(default=0, ge=0, le=100_000),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    event_types: list[str] | None = None
    if event_type and event_type.strip():
        requested = [s.strip() for s in event_type.split(",") if s.strip()]
        invalid = [s for s in requested if s not in ALLOWED_EVENT_TYPES]
        if invalid:
            raise HTTPException(
                status_code=status.HTTP_400_BAD_REQUEST,
                detail={
                    "error": "invalid_query",
                    "message": f"Invalid event_type filter: {', '.join(invalid)}.",
                },
            )
        event_types = requested

    parsed_severity: str | None = None
    if severity and severity.strip():
        raw = severity.strip()
        if raw not in ALLOWED_SEVERITIES:
            raise HTTPException(
                status_code=status.HTTP_400_BAD_REQUEST,
                detail={"error": "invalid_query", "message": f"Invalid severity filter: {raw}."},
            )
        parsed_severity = raw

    items, total = store.query_events(
        device_id=device_id.strip() if device_id and device_id.strip() else None,
        event_types=event_types,
        severity=parsed_severity,
        boot_session_id=(
            boot_session_id.strip() if boot_session_id and boot_session_id.strip() else None
        ),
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
