#pragma once
// Copy to firmware/include/local_backend_config.h (Git-ignored) when adding
// Wi-Fi or SIM800L GPRS/HTTPS telemetry upload to the ESP32 firmware.
// NEVER commit real API keys, HMAC secrets, or private keys to Git.

#define BACKEND_API_URL "https://your-backend-host/api/v1/telemetry"
#define BACKEND_DEVICE_ID "VC-ESP32-01"

// Generated via: python3 backend/scripts/provision_device_key.py --device-id VC-ESP32-01
#define BACKEND_API_KEY ""
#define BACKEND_HMAC_SECRET ""
