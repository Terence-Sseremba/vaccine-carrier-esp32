from __future__ import annotations

from fastapi import APIRouter, Depends, Response, status

from backend.app.api.deps import get_now_ms, get_settings, get_store
from backend.app.core.config import (
    API_CONTRACT_VERSION,
    NOMINAL_TEMP_MAX_C,
    NOMINAL_TEMP_MIN_C,
    PROTOTYPE_DISCLAIMER,
    Settings,
)
from backend.app.db.store import TelemetryStore
from backend.app.domain.state import utc_now_iso

router = APIRouter(tags=["health"])


@router.get("/health")
def get_health(
    response: Response,
    settings: Settings = Depends(get_settings),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    db_connected = store.ping()
    if not db_connected:
        response.status_code = status.HTTP_503_SERVICE_UNAVAILABLE
    return {
        "status": "ok" if db_connected else "degraded",
        "contract_version": API_CONTRACT_VERSION,
        "server_time": utc_now_iso(now_ms),
        "database": "connected" if db_connected else "unavailable",
        "stale_threshold_seconds": settings.stale_threshold_seconds,
        "nominal_range_c": {
            "min": NOMINAL_TEMP_MIN_C,
            "max": NOMINAL_TEMP_MAX_C,
        },
        "simulator_enabled": settings.simulator_enabled,
        "disclaimer": PROTOTYPE_DISCLAIMER,
    }
