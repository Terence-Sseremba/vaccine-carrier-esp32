from __future__ import annotations

from fastapi import APIRouter

from backend.app.api.v1 import devices, events, health, readings, simulator, telemetry

api_v1_router = APIRouter(prefix="/api/v1")
api_v1_router.include_router(health.router)
api_v1_router.include_router(telemetry.router)
api_v1_router.include_router(devices.router)
api_v1_router.include_router(readings.router)
api_v1_router.include_router(events.router)
api_v1_router.include_router(simulator.router)
