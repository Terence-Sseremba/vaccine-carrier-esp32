from __future__ import annotations

from fastapi import APIRouter, Body, Depends, HTTPException, status

from backend.app.api.deps import get_now_ms, get_settings, get_store, require_ingest_auth
from backend.app.core.config import Settings
from backend.app.db.store import TelemetryStore
from backend.app.domain.state import utc_now_iso
from backend.app.schemas.telemetry import ResetTriggerPayload, StaleTriggerPayload

router = APIRouter(
    prefix="/simulator",
    tags=["simulator"],
    dependencies=[Depends(require_ingest_auth)],
)


def _require_simulator_enabled(settings: Settings) -> None:
    if not settings.simulator_enabled:
        raise HTTPException(
            status_code=status.HTTP_403_FORBIDDEN,
            detail={
                "error": "simulator_disabled",
                "message": "Simulator endpoints are disabled in this environment.",
            },
        )


@router.post("/stale")
def trigger_stale(
    payload: StaleTriggerPayload,
    settings: Settings = Depends(get_settings),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    _require_simulator_enabled(settings)
    result = store.simulate_stale_device(
        device_id=payload.device_id,
        minutes_ago=payload.minutes_ago,
        now_ms=now_ms,
    )
    if not result:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail={
                "error": "simulated_device_not_found",
                "message": f"No simulated readings found for device '{payload.device_id}'.",
            },
        )
    return {
        "status": "stale_simulated",
        "device": result["status"],
        "event": result["event"],
    }


@router.post("/seed", status_code=status.HTTP_201_CREATED)
def trigger_seed(
    settings: Settings = Depends(get_settings),
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    _require_simulator_enabled(settings)
    seeded = store.seed_simulated_fixtures(now_ms=now_ms)
    return {
        "status": "seeded",
        **seeded,
        "server_time": utc_now_iso(now_ms),
    }


@router.post("/reset")
def trigger_reset(
    payload: ResetTriggerPayload = Body(default_factory=ResetTriggerPayload),
    settings: Settings = Depends(get_settings),
    store: TelemetryStore = Depends(get_store),
) -> dict:
    _require_simulator_enabled(settings)
    result = store.reset_simulated_data(payload.device_id)
    return {
        "status": "reset",
        "deleted_readings": result["deleted_readings"],
        "deleted_events": result["deleted_events"],
    }
