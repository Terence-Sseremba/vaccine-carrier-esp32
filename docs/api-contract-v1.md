# Vaccine Carrier Telemetry API Contract — Draft v1.0 (`v1`)

> **Status:** Draft for Milestone 1 (`VC-WEB-001`) review prior to ESP32 firmware integration.  
> **Base Path:** `/api/v1`  
> **Scope:** University prototype complementary monitoring API. Does **not** replace local OLED, GSM/SMS, or SD-card alerts.

---

## 1. Design Principles & Core Assumptions

### 1.1 Device Identity & Boot Sessions

- **`device_id`**: Stable identifier for a physical or simulated carrier unit (`^[A-Za-z0-9_-]{3,64}$`, e.g. `VC-SIM-01`).
- **`boot_session_id`**: Identifier generated on each MCU boot/reset cycle (`^[A-Za-z0-9_-]{3,64}$`, e.g. `BOOT-89A4`).
- **`sequence_number`**: Monotonically increasing non-negative integer (`>= 0`) scoped to `(device_id, boot_session_id)`. Resets when a new `boot_session_id` starts after a power cycle.

### 1.2 Timestamp & Uptime Policy (Critical)

- **No invented device measurement timestamp:** The ESP32 prototype is **not** assumed to have a battery-backed RTC or synchronized wall clock. Payloads do **not** require a device wall-clock timestamp, and the server never invents one.
- **Preserved device uptime:** `device_uptime_seconds` (integer seconds elapsed since last boot) is stored verbatim and surfaced distinctly in API responses and UI views.
- **Authoritative receipt timestamp:** `received_at` (ISO-8601 UTC string, e.g. `2026-12-11T09:24:12.000Z`) is assigned exclusively by the web server when the packet is ingested.
- **Freshness & Staleness:** Staleness is computed from `server_now - latest_reading.received_at > stale_threshold_seconds` (default `300` seconds). An old reading is **never** presented as a current safe reading.

### 1.3 Thermal Range & Operational States

Nominal vaccine cold-chain safe range: **2.0 °C to 8.0 °C** (inclusive).

Five mutually exclusive operational states (evaluated in strict precedence order):

1. `stale` — Latest server receipt exceeds `stale_threshold_seconds` (overrides all prior temperature states).
2. `invalid_sensor` — `sensor_valid === false` or `temperature_c === null`.
3. `low_alert` — `sensor_valid === true` and `temperature_c < 2.0`.
4. `high_alert` — `sensor_valid === true` and `temperature_c > 8.0`.
5. `normal` — `sensor_valid === true`, `2.0 <= temperature_c <= 8.0`, and fresh.

### 1.4 Duplicate Handling (Idempotency)

- Uniqueness key: **`(device_id, boot_session_id, sequence_number)`**.
- If a packet with an already-stored `(device_id, boot_session_id, sequence_number)` arrives (for example, due to an ESP32 retry after a transient GSM/Wi-Fi timeout):
  - The server **does not** insert a duplicate row or emit duplicate alerts.
  - The server responds with **`200 OK`** and `"duplicate": true`, returning the originally persisted reading.

### 1.5 Authentication Strategy (Prototype)

- **Write endpoints** (`POST /api/v1/telemetry`, `POST /api/v1/simulator/*`) require a pre-shared API key via either:
  - `Authorization: Bearer <INGEST_API_KEY>`, or
  - `X-API-Key: <INGEST_API_KEY>`
- Verification uses constant-time comparison (`crypto.timingSafeEqual`).
- Missing or invalid credentials return **`401 Unauthorized`**.
- **Read endpoints** (`GET /api/v1/health`, `GET /api/v1/devices`, `GET /api/v1/readings`, `GET /api/v1/events`) are read-only for the local prototype dashboard. Per-device tokens / mTLS / dashboard RBAC are deferred to post-M1 review.

### 1.6 Simulation Labeling

- Every ingested record carries `data_source` (`"simulated"` | `"device"`) and `is_simulated` (boolean).
- In Milestone 1, all simulator fixtures and UI-injected payloads explicitly set `data_source: "simulated"`.

---

## 2. Endpoints

### 2.1 `GET /api/v1/health`

Returns service health, contract version, and prototype framing metadata.

**Response `200 OK`:**

```json
{
  "status": "ok",
  "contract_version": "1.0.0",
  "server_time": "2026-12-11T09:24:12.000Z",
  "database": "connected",
  "stale_threshold_seconds": 300,
  "nominal_range_c": { "min": 2.0, "max": 8.0 },
  "simulator_enabled": true,
  "disclaimer": "University prototype complementary monitor. Not a certified medical device."
}
```

---

### 2.2 `POST /api/v1/telemetry` (Authenticated)

Ingests a single structured temperature reading or device event.

**Headers:**

- `Content-Type: application/json`
- `X-API-Key: <INGEST_API_KEY>` (or `Authorization: Bearer <INGEST_API_KEY>`)

**Request Body Schema:**

| Field                   | Type           | Required    | Rules                                                                                                             |
| ----------------------- | -------------- | ----------- | ----------------------------------------------------------------------------------------------------------------- |
| `device_id`             | string         | Yes         | 3–64 chars, `^[A-Za-z0-9_-]+$`                                                                                    |
| `boot_session_id`       | string         | Yes         | 3–64 chars, `^[A-Za-z0-9_-]+$`                                                                                    |
| `sequence_number`       | integer        | Yes         | `>= 0`                                                                                                            |
| `device_uptime_seconds` | integer        | Yes         | `>= 0` (seconds since device boot)                                                                                |
| `sensor_valid`          | boolean        | Yes         | `true` for valid probe reading, `false` for probe fault                                                           |
| `temperature_c`         | number \| null | Conditional | Required finite number (`-55` to `125`) when `sensor_valid: true`; `null` (or omitted) when `sensor_valid: false` |
| `raw_temperature_c`     | number \| null | No          | Optional raw/fault sentinel (e.g. `99.9` or `-127.0`) recorded for diagnostics when `sensor_valid: false`         |
| `event_type`            | string         | Yes         | `"periodic_reading" \| "alert_low" \| "alert_high" \| "sensor_fault" \| "recovery" \| "boot" \| "heartbeat"`      |
| `data_source`           | string         | No          | `"simulated"` (default in M1) or `"device"`                                                                       |
| `notes`                 | string         | No          | Max 280 chars                                                                                                     |

> **Strict Validation:** Unknown fields (such as an invented `measured_at` timestamp) are rejected with `400 Bad Request` (`strict()` schema) to prevent silent contract drift.

**Example Request (Normal Simulated Reading):**

```json
{
  "device_id": "VC-SIM-01",
  "boot_session_id": "BOOT-89A4",
  "sequence_number": 418,
  "device_uptime_seconds": 8075,
  "sensor_valid": true,
  "temperature_c": 4.6,
  "event_type": "periodic_reading",
  "data_source": "simulated"
}
```

**Example Response (`201 Created`):**

```json
{
  "status": "accepted",
  "duplicate": false,
  "contract_version": "1.0.0",
  "reading": {
    "id": 42,
    "device_id": "VC-SIM-01",
    "boot_session_id": "BOOT-89A4",
    "sequence_number": 418,
    "device_uptime_seconds": 8075,
    "sensor_valid": true,
    "temperature_c": 4.6,
    "raw_temperature_c": null,
    "event_type": "periodic_reading",
    "reading_state": "normal",
    "data_source": "simulated",
    "is_simulated": true,
    "notes": null,
    "received_at": "2026-12-11T09:24:12.000Z"
  },
  "generated_events": []
}
```

**Example Request (Invalid Sensor Reading):**

```json
{
  "device_id": "VC-SIM-01",
  "boot_session_id": "BOOT-89A4",
  "sequence_number": 419,
  "device_uptime_seconds": 8375,
  "sensor_valid": false,
  "temperature_c": null,
  "raw_temperature_c": 99.9,
  "event_type": "sensor_fault",
  "data_source": "simulated",
  "notes": "Simulated DS18B20 CRC/probe disconnect fault"
}
```

**Example Duplicate Response (`200 OK`):**

```json
{
  "status": "duplicate",
  "duplicate": true,
  "contract_version": "1.0.0",
  "reading": { "...existing persisted reading..." },
  "generated_events": []
}
```

**Example Validation Error (`400 Bad Request`):**

```json
{
  "error": "validation_error",
  "message": "Telemetry payload failed contract validation.",
  "details": [
    {
      "path": "boot_session_id",
      "message": "Required"
    }
  ]
}
```

**Example Authentication Error (`401 Unauthorized`):**

```json
{
  "error": "unauthorized",
  "message": "Valid API key required via Authorization: Bearer <key> or X-API-Key header."
}
```

---

### 2.3 `GET /api/v1/devices`

Returns all known devices with live operational state (including real-time staleness evaluation).

### 2.4 `GET /api/v1/devices/:deviceId/status`

Returns live status for one device, including `operational_state`, `is_stale`, `age_seconds`, `server_time`, `latest_reading`, `nominal_range_c`, and `stale_threshold_seconds`.

### 2.5 `GET /api/v1/readings`

Query parameters:

- `device_id` (optional)
- `state` (optional, comma-separated: `normal`, `low_alert`, `high_alert`, `invalid_sensor`)
- `sensor_valid` (`true` | `false`)
- `boot_session_id` (optional)
- `data_source` (`simulated` | `device`)
- `from` / `to` (optional ISO-8601 server receipt time bounds)
- `sort` (`newest` | `oldest`, default `newest`)
- `limit` (`1..500`, default `50`)
- `offset` (`>= 0`, default `0`)

### 2.6 `GET /api/v1/events`

Query parameters:

- `device_id`, `event_type`, `severity` (`info` | `warning` | `critical`), `boot_session_id`, `sort` (`newest` | `oldest`), `limit`, `offset`.

### 2.7 Simulator Endpoints (Milestone 1 Prototype Only, Authenticated)

Available only when `SIMULATOR_ENABLED=true`:

- `POST /api/v1/simulator/stale` — Ages the latest simulated reading's server receipt timestamp by `minutes` (default `18`) and records a `stale_detected` simulated event so reviewers can verify stale-state UI overrides immediately.
- `POST /api/v1/simulator/seed` — Populates deterministic simulated history covering normal, low, high, invalid sensor, recovery, and stale-gap cases.
- `POST /api/v1/simulator/reset` — Deletes simulated records for a specific `device_id` or all simulated devices.

---

## 3. Open Questions for Pre-Firmware Review

1. **Per-device credentials:** Should Milestone 2 move from a shared `INGEST_API_KEY` to per-device API tokens or HMAC request signing?
2. **Batch uploads:** When the ESP32 reconnects after an offline period (SD-buffered readings), should we add `POST /api/v1/telemetry/batch` with an array of up to 50 records?
3. **Stale threshold:** Confirm whether `300s` (5 minutes) matches the planned ESP32 transmission interval + GSM retry budget.
4. **Raw fault codes:** Should firmware send an explicit `fault_code` enum (e.g., `PROBE_DISCONNECTED`, `CRC_MISMATCH`, `ADC_OUT_OF_RANGE`) alongside `sensor_valid: false`?
