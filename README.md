# Vaccine Carrier — Web Monitoring Foundation (`VC-WEB-001`)

> **Prototype Notice:** This is a university prototype complementary web monitoring application — **not a certified medical device**. It does **not** replace local OLED display, GSM/SMS alerts, SD-card logging, or physical monitoring on the carrier. Milestone 1 uses clearly labeled **simulated device data** (`data_source: "simulated"`) and does not prove physical ESP32 integration.

---

## 1. Overview & Milestone 1 Capabilities

- **Responsive Clinical Telemetry Dashboard:** Displays latest carrier temperature against the nominal **2.0–8.0 °C** cold-chain range, reading validity, operational alert state, independent device uptime, and server receipt time.
- **5 Mutually Exclusive Operational States:** Unmistakably distinguishes `Normal`, `Low Alert (< 2.0 °C)`, `High Alert (> 8.0 °C)`, `Invalid Sensor`, and `Stale / Offline`. **Safety rule:** Stale data always overrides prior safe styling so an old reading is never presented as a current safe reading.
- **Authenticated Versioned API (`/api/v1`):** Validates structured payloads with strict Zod schemas, rejects malformed (`400`) and unauthorized (`401`) requests, handles retries idempotently on `(device_id, boot_session_id, sequence_number)`, and never invents a device measurement timestamp.
- **Persistent SQLite Storage & Filterable History:** Stores readings and derived cold-chain events (excursions, sensor faults, recoveries, stale/reconnection transitions) with ordering and multi-criteria filtering.
- **Simulator Controls & Fixtures:** Built-in UI Simulator Drawer and CLI simulator (`npm run simulate`) covering normal, low, high, invalid sensor, recovery, stale/disconnected, duplicate, malformed, and unauthorized cases.

---

## 2. Technology Stack & Rationale

| Layer            | Choice                                                         | Rationale                                                                                                                               |
| ---------------- | -------------------------------------------------------------- | --------------------------------------------------------------------------------------------------------------------------------------- |
| **Language**     | TypeScript (strict mode)                                       | Single shared contract (`shared/`) between API, validation schemas, state rules, and UI prevents drift.                                 |
| **Backend**      | Python 3.11+ + FastAPI + Pydantic v2 + SQLite                  | Strict schema validation, interactive OpenAPI `/docs`, ESP32 firmware CSV/batch ingestion, and per-device API key / HMAC / Ed25519 authentication. |
| **Database**     | SQLite (`sqlite3`, WAL mode locally, `:memory:` in tests)      | Zero external services locally; stores devices, readings, cold-chain events, and hashed device credentials. |
| **Frontend**     | React 19 + Vite + Tailwind CSS                                 | Fast production builds, responsive desktop/mobile layout implementing the Vaccine Carrier Monitor design system tokens.                 |
| **Testing & QA** | Vitest + Supertest + React Testing Library + ESLint + Prettier | Fast unit, schema, SQLite persistence, HTTP API, and UI state tests with reproducible CI checks.                                        |

---

## 3. Repository Structure

```text
.
├── frontend/                     # React + Vite + Tailwind responsive dashboard
│   └── src/
│       ├── components/           # HeroStatusSection, TemperatureTrendChart, HistoryEventsSection, SimulatorDrawer
│       └── lib/api.ts            # Typed /api/v1 client
├── backend/                      # Python FastAPI API, SQLite store, ESP32 CSV/batch ingest & device key auth
│   ├── app/
│   │   ├── main.py               # FastAPI app factory, CORS, strict 400 error handler, static SPA serving
│   │   ├── core/                 # Settings (.env) & API key / HMAC-SHA256 / Ed25519 public-key verification
│   │   ├── domain/               # 5-state evaluator, DS18B20 fault rules, firmware CSV parser, simulator fixtures
│   │   ├── db/store.py           # SQLite TelemetryStore (devices, readings, events, device_credentials)
│   │   ├── schemas/              # Strict Pydantic v2 contracts
│   │   └── api/v1/               # /api/v1 routers (health, telemetry, devices, readings, events, simulator)
│   ├── esp32/                    # ESP32 integration guide & safe local_backend_config.example.h template
│   ├── scripts/                  # seed.py & provision_device_key.py
│   └── tests/                    # Python stdlib core tests & FastAPI pytest integration tests
├── firmware/                     # ESP32 PlatformIO firmware, headers, C++17 host tests & hardware docs
│   ├── platformio.ini            # PlatformIO ESP32 project configuration
│   ├── include/                  # Config, logic, SMS policy/transport, logging, OLED & storage headers
│   ├── src/                      # ESP32 firmware entry point & storage/UART drivers
│   ├── test/                     # Standalone C++17 host-side unit/regression tests
│   └── docs/                     # Firmware engineering decisions, milestones & schematic handoff
├── shared/                       # Shared API contract schemas, 5-state evaluator, simulator fixtures
├── scripts/                      # CLI seed, simulator runner, secret hygiene check
├── tests/                        # Frontend UI & shared contract Vitest suites
│   ├── frontend/
│   └── shared/
├── docs/api-contract-v1.md       # Draft versioned API contract for pre-firmware review
└── .github/workflows/
    ├── web-ci.yml                # Frontend & shared lint, typecheck, security, tests & build CI
    ├── backend-ci.yml            # FastAPI Ruff lint & unittest/pytest CI
    └── firmware-ci.yml           # Firmware host C++17 test suite CI
```

---

## 4. Setup & Local Run Commands

### Prerequisites

- Node.js **22.13+** (tested on Node 22/26) and npm.

### Installation

```bash
cp .env.example .env
npm ci
```

### Run Locally (API + Dashboard)

```bash
npm run dev
```

- **Dashboard:** `http://localhost:5173`
- **API:** `http://localhost:4000/api/v1/health`

On first start in `development` mode with an empty database, the server seeds clearly labeled Milestone 1 simulated history for `VC-SIM-01` and `VC-SIM-02`. You can also seed or reset manually:

```bash
npm run seed
```

### Production Build & Deployment

- **Deployment Guide (Vercel + Render):** See [docs/DEPLOYMENT.md](docs/DEPLOYMENT.md) — ready-to-use [`vercel.json`](vercel.json) (frontend) and [`render.yaml`](render.yaml) (FastAPI backend Blueprint) are included at the repository root.

```bash
npm run build
NODE_ENV=production INGEST_API_KEY="replace-with-strong-key" npm start
```

---

## 5. Local Demo Walkthrough (Verification Steps)

1. Start the app with `npm run dev` and open `http://localhost:5173`.
2. Verify the top prototype disclaimer, `SIMULATED` badges, live temperature (`4.6 °C`), 2–8 °C gauge, and separate **Last Received (Server Time)** vs **Device Uptime (Independent Clock)**.
3. Click **Simulator Controls** in the top-right header to open the drawer:
   - Click **Low (< 2 °C)**, **High (> 8 °C)**, **Invalid Sensor**, and **Recovery** — observe the Hero banner, gauge, trend chart, Readings History, and Event Log update persistently.
   - Click **Stale / Disconnected (+18m gap)** — verify that prior safe/normal styling is completely overridden to **STALE** (`Data Stale — Range Unverified`).
   - Click **Test 400 Malformed** and **Test 401 Unauth** — inspect the live rejection feedback cards in the drawer.
4. Use the **History & Events** tab switcher, quick state filters, validity dropdown, session filter, and sort selector.
5. Refresh the browser (or restart the server) to verify records persist in SQLite (`./data/vaccine-carrier.db`).

### CLI Simulator & `curl` Verification

```bash
# Run full simulated scenario sequence (normal -> low -> high -> invalid -> recovery -> duplicate)
npm run simulate demo

# Trigger individual cases
npm run simulate low
npm run simulate invalid
npm run simulate stale
npm run simulate malformed
npm run simulate unauthorized
```

Direct `curl` examples:

```bash
# 1. Valid authenticated simulated reading (201 Created)
curl -i -X POST http://localhost:4000/api/v1/telemetry \
  -H "Content-Type: application/json" \
  -H "X-API-Key: local-dev-prototype-ingest-key-001" \
  -d '{
    "device_id": "VC-SIM-01",
    "boot_session_id": "BOOT-89A4",
    "sequence_number": 500,
    "device_uptime_seconds": 9100,
    "sensor_valid": true,
    "temperature_c": 4.7,
    "event_type": "periodic_reading",
    "data_source": "simulated"
  }'

# 2. Unauthorized request (401 Unauthorized)
curl -i -X POST http://localhost:4000/api/v1/telemetry \
  -H "Content-Type: application/json" \
  -d '{"device_id":"VC-SIM-01"}'

# 3. Malformed payload (400 Bad Request)
curl -i -X POST http://localhost:4000/api/v1/telemetry \
  -H "Content-Type: application/json" \
  -H "X-API-Key: local-dev-prototype-ingest-key-001" \
  -d '{"device_id":"VC-SIM-01","temperature_c":4.7}'
```

---

## 6. Automated Tests & CI Checks

```bash
npm run security:check  # Scans source for accidental secrets, private keys, or phone numbers
npm run format:check    # Prettier formatting verification
npm run lint            # ESLint static checks
npm run typecheck       # Strict TypeScript compilation checks (backend + shared + frontend)
npm test                # Vitest unit, Zod schema, SQLite persistence, Supertest API, and React UI tests
npm run build           # Production backend compile + Vite frontend bundle
```

GitHub Actions workflows [`.github/workflows/web-ci.yml`](.github/workflows/web-ci.yml) and [`.github/workflows/firmware-ci.yml`](.github/workflows/firmware-ci.yml) verify the web stack and the ESP32 host C++17 test suite automatically without real ESP32 hardware, production credentials, or paid services. See [`firmware/README.md`](firmware/README.md) for PlatformIO and standalone C++ test instructions.

---

## 7. API Contract

See [docs/api-contract-v1.md](docs/api-contract-v1.md) for the complete versioned v1.0 draft contract covering device identity, boot/session identity, sequence numbers, independent uptime, validity, event types, duplicate handling, authentication, and timestamp assumptions.

---

## 8. Known Limitations & Recommended Next Steps

### Known Limitations (Milestone 1)

- **Simulated data only:** No physical ESP32 firmware or GSM/Wi-Fi connectivity is integrated yet.
- **Single prototype ingestion key:** Uses a shared `INGEST_API_KEY` header for Milestone 1; per-device credentials/rotation are planned before hardware field trials.
- **Read endpoints unauthenticated locally:** Dashboard reads are open for local prototype review; operator authentication/RBAC should be added before any public deployment.
- **Single-node SQLite:** Ideal for prototype/local verification; multi-instance cloud hosting later would warrant managed PostgreSQL.

### Recommended Next Steps (Milestone 2 Discussion)

1. Review and freeze `docs/api-contract-v1.md` together before writing ESP32 HTTP/GSM client code.
2. Confirm batch ingestion (`POST /api/v1/telemetry/batch`) for SD-buffered offline uploads after reconnection.
3. Align on per-device authentication tokens and TLS/certificate strategy for ESP32.
4. Decide hosting target and operator access policy prior to any public deployment.
