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
        cors_origin="https://vaccine-carrier.vercel.app/",
        cors_origin_regex=r"^https://.*\.vercel\.app$",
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
    root = tc.get("/")
    assert root.status_code == 200
    assert root.json()["service"] == "vaccine-carrier-api"
    assert root.headers["x-content-type-options"] == "nosniff"
    assert root.headers["x-frame-options"] == "DENY"

    res = tc.get("/api/v1/health", headers={"Origin": "https://vaccine-carrier.vercel.app"})
    assert res.status_code == 200
    assert res.json()["status"] == "ok"
    assert res.headers["access-control-allow-origin"] == "https://vaccine-carrier.vercel.app"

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


def test_ed25519_ssh_public_key_firmware_csv_batch_and_simulator(client):
    import base64

    from cryptography.hazmat.primitives import serialization
    from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PrivateKey

    tc, _ = client

    # Generate an ephemeral Ed25519 keypair in memory (never written to disk or repo)
    priv_key = Ed25519PrivateKey.generate()
    ssh_pub = (
        priv_key.public_key()
        .public_bytes(
            encoding=serialization.Encoding.OpenSSH,
            format=serialization.PublicFormat.OpenSSH,
        )
        .decode("ascii")
        + " vc-esp32-ed25519"
    )

    prov = tc.post(
        "/api/v1/devices/VC-ESP32-ED/credentials",
        headers={"X-API-Key": TEST_KEY},
        json={"label": "Ed25519 Carrier", "enable_hmac": False, "ssh_public_key": ssh_pub},
    )
    assert prov.status_code == 201
    assert prov.json()["credential"]["has_ssh_public_key"] is True

    csv_body = json.dumps(
        {
            "device_id": "VC-ESP32-ED",
            "csv_text": (
                "boot_id,sequence,uptime_ms,temperature_c,status,valid\r\n"
                '"boot-abcdef01-23456789",1,30000,4.50,NORMAL,1\r\n'
                '"boot-abcdef01-23456789",2,60000,9.10,HIGH,1\r\n'
            ),
        }
    ).encode()
    sig_b64 = base64.b64encode(priv_key.sign(b"n1." + csv_body)).decode("ascii")

    res = tc.post(
        "/api/v1/firmware/csv",
        content=csv_body,
        headers={
            "Content-Type": "application/json",
            "X-Device-Id": "VC-ESP32-ED",
            "X-Device-Nonce": "n1",
            "X-Device-Signature": f"ed25519={sig_b64}",
        },
    )
    assert res.status_code == 201
    assert res.json()["accepted"] == 2

    # Batch upload + idempotency
    batch_res = tc.post(
        "/api/v1/telemetry/batch",
        headers={"X-API-Key": TEST_KEY},
        json={
            "records": [
                {
                    "device_id": "VC-ESP32-ED",
                    "boot_session_id": "boot-abcdef01-23456789",
                    "sequence_number": 2,
                    "device_uptime_seconds": 60,
                    "sensor_valid": True,
                    "temperature_c": 9.1,
                    "event_type": "alert_high",
                    "data_source": "device",
                },
                {
                    "device_id": "VC-ESP32-ED",
                    "boot_session_id": "boot-abcdef01-23456789",
                    "sequence_number": 3,
                    "device_uptime_seconds": 90,
                    "sensor_valid": True,
                    "temperature_c": 5.0,
                    "event_type": "recovery",
                    "data_source": "device",
                },
            ]
        },
    )
    assert batch_res.status_code == 201
    assert batch_res.json()["duplicates"] == 1
    assert batch_res.json()["accepted"] == 1

    # Devices, readings, events & simulator flow
    seed = tc.post("/api/v1/simulator/seed", headers={"X-API-Key": TEST_KEY})
    assert seed.status_code == 201
    devices = tc.get("/api/v1/devices")
    assert devices.status_code == 200
    assert devices.json()["total"] >= 3
    stale = tc.post(
        "/api/v1/simulator/stale",
        headers={"X-API-Key": TEST_KEY},
        json={"device_id": "VC-SIM-01", "minutes_ago": 18},
    )
    assert stale.status_code == 200
    assert stale.json()["device"]["operational_state"] == "stale"
    reset = tc.post(
        "/api/v1/simulator/reset",
        headers={"X-API-Key": TEST_KEY},
        json={"device_id": "VC-SIM-01"},
    )
    assert reset.status_code == 200
    assert reset.json()["deleted_readings"] > 0

