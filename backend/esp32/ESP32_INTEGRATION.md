# ESP32 Firmware ↔ FastAPI Backend Integration Guide

> **Current Firmware Scope (`firmware/src/main.cpp`):** The ESP32 firmware currently handles local DS18B20 sensing, OLED display, SIM800L **SMS**, and FatFs/CSV logging (`firmware/include/logging_core.h`). It does **not** yet run Wi-Fi/GPRS HTTP uploads on the microcontroller. This guide documents how the FastAPI backend is already wired to receive ESP32 data securely as soon as HTTP/GSM transport is added.

---

## 1. Why HTTPS + Device Keys / HMAC / Ed25519 (Not Raw SSH)

An ESP32 microcontroller does **not** talk to a FastAPI REST API over SSH (SSH is for remote shells and Git). Instead, the backend supports **three** secure key-based authentication modes over **HTTPS (TLS)**, all bound to a specific `device_id` so one carrier cannot spoof another:

1. **Per-Device API Key (`X-API-Key` / `Authorization: Bearer`)** — Simplest for ESP32 (`WiFiClientSecure` or SIM800L HTTPS). The backend stores only a **SHA-256 hash** in SQLite (`device_credentials`).
2. **HMAC-SHA256 Signed Requests (`X-Device-Id`, `X-Device-Nonce`, `X-Device-Signature`)** — Uses ESP32's built-in `mbedtls_md_hmac` (SHA-256) to sign the exact raw JSON body (`sha256=<hex>`), preventing tampering even if a proxy is in between.
3. **SSH-Style Ed25519 Public-Key Signatures (`X-Device-Id`, `X-Device-Signature: ed25519=<base64>`)** — Register only the device/gateway's **OpenSSH Ed25519 public key** (`ssh-ed25519 AAAA...`) on the backend. The private key never leaves the device/gateway and is never stored on the server or in Git.

---

## 2. Provisioning a Device Key (Never Committed to Git)

Run the provisioning script locally:

```bash
# Option A: Generate per-device API key + HMAC secret and write a Git-ignored C++ header
python3 backend/scripts/provision_device_key.py \
  --device-id VC-ESP32-01 \
  --label "Carrier Unit 1" \
  --write-header firmware/include/local_backend_config.h

# Option B: Also generate an Ed25519 keypair in Git-ignored ./data/device-keys/
python3 backend/scripts/provision_device_key.py \
  --device-id VC-ESP32-01 \
  --generate-ed25519-dir ./data/device-keys
```

You can also provision or rotate keys via the admin endpoint:

```bash
curl -X POST http://localhost:4000/api/v1/devices/VC-ESP32-01/credentials \
  -H "X-API-Key: <ADMIN_API_KEY>" \
  -H "Content-Type: application/json" \
  -d '{
    "label": "Carrier Unit 1",
    "enable_hmac": true,
    "ssh_public_key": "ssh-ed25519 AAAA... vc-esp32-01"
  }'
```

---

## 3. Alignment with `firmware/` Data Formats

The FastAPI backend mirrors the exact contracts in `firmware/`:

| Firmware Source | Backend Mapping |
| --- | --- |
| `firmware/include/config.h` (`2.0f..8.0f °C`) | `NOMINAL_TEMP_MIN_C = 2.0`, `NOMINAL_TEMP_MAX_C = 8.0` |
| `firmware/include/logic.h` (`<= -126.0`, `== 85.0`, `NaN`) | Automatically classified as `invalid_sensor` for `data_source: "device"` (raw sentinel preserved in `raw_temperature_c`) |
| `firmware/src/main.cpp` (`boot-%08lx-%08lx`) | Accepted directly as `boot_session_id` |
| `firmware/include/logging_core.h` (`TEMPERATURE_HEADER`) | `POST /api/v1/firmware/csv` parses `boot_id,sequence,uptime_ms,temperature_c,status,valid` directly |
| Offline SD-buffered records | `POST /api/v1/telemetry/batch` ingests up to 50 records idempotently per `(device_id, boot_session_id, sequence_number)` |

### Example Single ESP32 JSON Upload (`POST /api/v1/telemetry`)

```json
{
  "device_id": "VC-ESP32-01",
  "boot_session_id": "boot-1a2b3c4d-5e6f7081",
  "sequence_number": 12,
  "device_uptime_seconds": 360,
  "sensor_valid": true,
  "temperature_c": 4.5,
  "event_type": "periodic_reading",
  "data_source": "device"
}
```

### Example Offline SD CSV Upload (`POST /api/v1/firmware/csv`)

```json
{
  "device_id": "VC-ESP32-01",
  "csv_text": "boot_id,sequence,uptime_ms,temperature_c,status,valid\r\n\"boot-1a2b3c4d-5e6f7081\",1,30000,4.60,NORMAL,1\r\n\"boot-1a2b3c4d-5e6f7081\",2,60000,,SENSOR_ERROR,0\r\n"
}
```
