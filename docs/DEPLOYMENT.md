# Deployment Guide — Backend (Render) & Frontend (Vercel)

> **Prototype Notice:** University prototype complementary web monitor — not a certified medical device.

---

## 1. Deploy the FastAPI Backend on Render

This repository includes a ready-to-use Render Blueprint at [`render.yaml`](../render.yaml).

### Option A — Blueprint Deploy (Recommended)
1. Push your `main` branch to GitHub.
2. In the [Render Dashboard](https://dashboard.render.com/), click **New + → Blueprint**.
3. Connect your GitHub repository (`vaccine-carrier-esp32`) and select branch **`main`**.
4. Render reads `render.yaml` automatically and prompts you for **`CORS_ORIGIN`**:
   - Enter your Vercel URL once deployed (e.g. `https://vaccine-carrier.vercel.app`), or temporarily leave it as `https://localhost:5173` and update it right after Step 2.
5. Click **Apply**. Render will:
   - Install dependencies (`pip install -r backend/requirements.txt`)
   - Auto-generate secure random `INGEST_API_KEY` and `ADMIN_API_KEY` values
   - Start Uvicorn (`uvicorn backend.app.main:app --host 0.0.0.0 --port $PORT`)
   - Verify health via `GET /api/v1/health`

### Option B — Manual Render Web Service
If creating a Web Service manually instead of using Blueprint:
- **Root Directory:** *(leave blank — repository root)*
- **Runtime:** `Python 3`
- **Build Command:** `pip install -r backend/requirements.txt`
- **Start Command:** `uvicorn backend.app.main:app --host 0.0.0.0 --port $PORT`
- **Health Check Path:** `/api/v1/health`
- **Required Environment Variables:**
  - `PYTHON_VERSION=3.12.8`
  - `NODE_ENV=production`
  - `DATABASE_PATH=./data/vaccine-carrier.db`
  - `INGEST_API_KEY=<generate-strong-random-key>`
  - `ADMIN_API_KEY=<generate-strong-random-key>`
  - `CORS_ORIGIN=https://<your-project>.vercel.app`
  - `CORS_ORIGIN_REGEX=^https://.*\.vercel\.app$` *(optional, enables Vercel preview URLs)*
  - `SIMULATOR_ENABLED=true` *(set `false` before physical field trials)*
  - `AUTO_SEED_ON_EMPTY=true` *(set `false` before physical field trials)*

### Verify Render Backend
Open `https://<your-render-service>.onrender.com/api/v1/health` (and `/docs` for interactive Swagger UI).

> **SQLite Persistence Note (Free vs. Paid Render Plan):** Render's Free tier uses ephemeral disk storage, so SQLite data resets on redeploy or sleep restart (which is fine for demos with `AUTO_SEED_ON_EMPTY=true`). For durable persistence across restarts, upgrade to Render Starter+, uncomment the `disk:` block in `render.yaml`, and set `DATABASE_PATH=/var/data/vaccine-carrier.db` (or migrate to PostgreSQL).

---

## 2. Deploy the React Frontend on Vercel

This repository includes [`vercel.json`](../vercel.json) configured for `frontend/` (Vite + React).

1. In the [Vercel Dashboard](https://vercel.com/new), import your GitHub repository (`vaccine-carrier-esp32`).
2. Keep **Root Directory** at the repository root (`.` — `vercel.json` handles `npm run build:frontend` and `outputDirectory: frontend/dist` automatically, while keeping `shared/` accessible during TypeScript compilation).
3. Add **Environment Variables** in Vercel:
   - **`VITE_API_BASE_URL`** = `https://<your-render-service>.onrender.com` *(no trailing slash needed; stripped automatically if present)*
   - **`VITE_DEMO_INGEST_KEY`** = *(optional — only set for Milestone 1 prototype demos if you want the Simulator Drawer pre-filled; leave blank in production)*
4. Click **Deploy**.

---

## 3. Connect CORS & Verify End-to-End

1. Copy your live Vercel URL (e.g., `https://vaccine-carrier.vercel.app`).
2. In Render → your `vaccine-carrier-api` service → **Environment**, set:
   - `CORS_ORIGIN=https://vaccine-carrier.vercel.app`
3. Save (Render auto-restarts) and open your Vercel dashboard — verify devices, temperature gauge, history, and `/api/v1/health` load cleanly with no CORS errors in browser DevTools.

---

## 4. Provisioning an ESP32 Key Against the Live Render Backend

Once Render is live over HTTPS, provision a per-device key via the admin endpoint:

```bash
curl -X POST https://<your-render-service>.onrender.com/api/v1/devices/VC-ESP32-01/credentials \
  -H "X-API-Key: <YOUR_RENDER_ADMIN_API_KEY>" \
  -H "Content-Type: application/json" \
  -d '{
    "label": "Field Carrier 01",
    "enable_hmac": true
  }'
```

Save the returned `api_key` and `hmac_secret` in your Git-ignored `firmware/include/local_backend_config.h` (see [`backend/esp32/local_backend_config.example.h`](../backend/esp32/local_backend_config.example.h)).
