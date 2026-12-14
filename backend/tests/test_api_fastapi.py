"""FastAPI HTTP integration tests (run with `pytest backend/tests`)."""

from __future__ import annotations

import json
from pathlib import Path

import pytest

fastapi = pytest.importorskip("fastapi")
from fastapi.testclient import TestClient  # noqa: E402

from backend.app.core.config import Settings  # noqa: E402
from backend.app.core.security import compute_hmac_signature  # noqa: E402
from backend.app.db.store import TelemetryStore  # noqa: E402
from backend.app.main import create_app  # noqa: E402

TEST_KEY = "test-suite-ingest-key-vc-web-001"


@pytest.fixture()
def client():
    now_box = [1797242400000]  # 2026-12-14T10:00:00.000Z
    settings = Settings(
        node_env="test",
        host="127.0.0.1",
        port=4000,
        database_path=":memory:",
        ingest_api_key=TEST_KEY,
        admin_api_key=TEST_KEY,
        cors_origin="*",
        stale_threshold_seconds=300,
        simulator_enabled=True,
        auto_seed_on_empty=False,
        frontend_dist_dir=Path("/nonexistent"),
    )
    store = TelemetryStore(":memory:", stale_threshold_seconds=300)
    app = create_app(settings=settings, store=store, clock=lambda: now_box[0])
    with TestClient(app) as tc:
        yield tc, now_box
    store.close()


def test_health_and_auth_and_strict_400_validation(client):
    tc, _ = client
    res = tc.get("/api/v1/health")
    assert res.status_code == 200
    assert res.json()["status"] == "ok"

    # Missing auth -> 401
    unauth = tc.post("/api/v1/telemetry", json={"device_id": "VC-SIM-01"})
    assert unauth.status_code == 401
    assert unauth.json()["error"] == "unauthorized"

    # Malformed / unknown field (invented measured_at) -> 400
    bad = tc.post(
        "/api/v1/telemetry",
        headers={"X-API-Key": TEST_KEY},
        json={
            "device_id": "VC-SIM-01",
            "boot_session_id": "BOOT-89A4",
            "sequence_number": 1,
            "device_uptime_seconds": 60,
            "sensor_valid": True,
            "temperature_c": 4.6,
            "event_type": "periodic_reading",
            "measured_at": "2026-12-14T10:00:00Z",
        },
    )
    assert bad.status_code == 400
    assert bad.json()["error"] == "validation_error"


def test_per_device_provisioning_hmac_and_binding(client):
    tc, _ = client
    prov = tc.post(
        "/api/v1/devices/VC-ESP32-01/credentials",
        headers={"X-API-Key": TEST_KEY},
        json={"label": "ESP32 Lab Carrier", "enable_hmac": True},
    )
    assert prov.status_code == 201
    data = prov.json()
    device_key = data["api_key"]
    hmac_secret = data["hmac_secret"]

    payload = {
        "device_id": "VC-ESP32-01",
        "boot_session_id": "boot-00001111-22223333",
        "sequence_number": 1,
        "device_uptime_seconds": 30,
        "sensor_valid": True,
        "temperature_c": 4.8,
        "event_type": "periodic_reading",
        "data_source": "device",
    }

    # Authenticated with per-device API key -> 201
    ok = tc.post("/api/v1/telemetry", headers={"X-API-Key": device_key}, json=payload)
    assert ok.status_code == 201
    assert ok.json()["reading"]["reading_state"] == "normal"

    # Spoofing another device_id with VC-ESP32-01's key -> 403
    spoof = tc.post(
        "/api/v1/telemetry",
        headers={"X-API-Key": device_key},
        json={**payload, "device_id": "VC-ESP32-99", "sequence_number": 2},
    )
    assert spoof.status_code == 403
    assert spoof.json()["error"] == "device_id_mismatch"

    # Authenticated with HMAC-SHA256 signature -> 201
    payload2 = {**payload, "sequence_number": 2, "temperature_c": 85.0}
    raw_body = json.dumps(payload2).encode("utf-8")
    sig = compute_hmac_signature(hmac_secret, raw_body, nonce="seq-2")
    signed = tc.post(
        "/api/v1/telemetry",
        content=raw_body,
        headers={
            "Content-Type": "application/json",
            "X-Device-Id": "VC-ESP32-01",
            "X-Device-Nonce": "seq-2",
            "X-Device-Signature": f"sha256={sig}",
        },
    )
    assert signed.status_code == 201
    # 85.0 C DS18B20 sentinel normalized to invalid_sensor per firmware/include/logic.h
    assert signed.json()["reading"]["reading_state"] == "invalid_sensor"
    assert signed.json()["reading"]["sensor_valid"] is False
    assert signed.json()["reading"]["raw_temperature_c"] == 85.0
