# Vaccine Carrier — FastAPI Backend (`backend/`)

FastAPI + Pydantic v2 + SQLite backend implementing [docs/api-contract-v1.md](../docs/api-contract-v1.md) plus ESP32 firmware CSV/batch ingestion and per-device key authentication.

## Quickstart

From the repository root:

```bash
python3 -m venv backend/.venv
source backend/.venv/bin/activate
pip install -r backend/requirements.txt

# Seed simulated Milestone 1 telemetry (optional — auto-seeds in development on empty DB)
python3 backend/scripts/seed.py

# Start FastAPI on port 4000 (matched by frontend/vite.config.ts proxy)
uvicorn backend.app.main:app --reload --host 0.0.0.0 --port 4000
```

- **Interactive Swagger UI:** `http://localhost:4000/docs`
- **Health Check:** `http://localhost:4000/api/v1/health`

## ESP32 Device Key Provisioning

See [esp32/ESP32_INTEGRATION.md](esp32/ESP32_INTEGRATION.md) for API key, HMAC-SHA256, and Ed25519 SSH-style public-key authentication details.

```bash
python3 backend/scripts/provision_device_key.py \
  --device-id VC-ESP32-01 \
  --label "Carrier Unit 1" \
  --write-header firmware/include/local_backend_config.h
```

## Running Tests

```bash
# Pure Python stdlib core tests (works without external packages)
python3 -m unittest discover -s backend/tests -p "test_core_*.py" -v

# Full FastAPI HTTP integration tests (after pip install -r backend/requirements.txt)
pytest backend/tests -v
```
