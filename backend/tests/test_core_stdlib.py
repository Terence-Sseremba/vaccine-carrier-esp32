"""Core backend tests runnable with Python stdlib only (`python3 -m unittest`)."""

from __future__ import annotations

import base64
import unittest

from backend.app.core.security import (
    compute_hmac_signature,
    generate_device_api_key,
    generate_hmac_secret,
    hash_secret,
    validate_ssh_ed25519_public_key,
    verify_hmac_signature,
)
from backend.app.db.store import TelemetryStore
from backend.app.domain.firmware_csv import parse_firmware_temperature_csv
from backend.app.domain.state import (
    evaluate_operational_state,
    evaluate_reading_state,
    is_ds18b20_fault_value,
    normalize_reading_temperature,
)


class TestDomainStateAndFirmwareAlignment(unittest.TestCase):
    def test_nominal_boundaries_match_firmware_config(self) -> None:
        self.assertEqual(evaluate_reading_state(True, 2.0), "normal")
        self.assertEqual(evaluate_reading_state(True, 4.6), "normal")
        self.assertEqual(evaluate_reading_state(True, 8.0), "normal")
        self.assertEqual(evaluate_reading_state(True, 1.99), "low_alert")
        self.assertEqual(evaluate_reading_state(True, 8.01), "high_alert")
        self.assertEqual(evaluate_reading_state(False, 4.6), "invalid_sensor")
        self.assertEqual(evaluate_reading_state(True, None), "invalid_sensor")

    def test_ds18b20_firmware_sentinels_rejected_for_device_source(self) -> None:
        self.assertTrue(is_ds18b20_fault_value(-127.0))
        self.assertTrue(is_ds18b20_fault_value(-126.0))
        self.assertTrue(is_ds18b20_fault_value(85.0))
        self.assertFalse(is_ds18b20_fault_value(4.5))

        valid, temp, raw = normalize_reading_temperature(True, 85.0, None, "device")
        self.assertFalse(valid)
        self.assertIsNone(temp)
        self.assertEqual(raw, 85.0)

        valid2, temp2, raw2 = normalize_reading_temperature(True, -127.0, None, "device")
        self.assertFalse(valid2)
        self.assertIsNone(temp2)
        self.assertEqual(raw2, -127.0)

    def test_staleness_overrides_normal_state(self) -> None:
        fresh = evaluate_operational_state(
            "normal",
            "2026-12-14T10:00:00.000Z",
            now_ms=1797242500000,  # +100s
            stale_threshold_seconds=300,
        )
        self.assertEqual(fresh.operational_state, "normal")
        self.assertFalse(fresh.is_stale)

        stale = evaluate_operational_state(
            "normal",
            "2026-12-14T10:00:00.000Z",
            now_ms=1797243000000,  # +600s
            stale_threshold_seconds=300,
        )
        self.assertEqual(stale.operational_state, "stale")
        self.assertTrue(stale.is_stale)


class TestFirmwareCsvAndSqliteStore(unittest.TestCase):
    def setUp(self) -> None:
        self.store = TelemetryStore(":memory:", stale_threshold_seconds=300)

    def tearDown(self) -> None:
        self.store.close()

    def test_parse_and_ingest_firmware_logging_core_csv(self) -> None:
        csv_text = (
            "boot_id,sequence,uptime_ms,temperature_c,status,valid\r\n"
            '"boot-1a2b3c4d-5e6f7081",1,30000,4.60,NORMAL,1\r\n'
            '"boot-1a2b3c4d-5e6f7081",2,60000,9.40,HIGH,1\r\n'
            '"boot-1a2b3c4d-5e6f7081",3,90000,,SENSOR_ERROR,0\r\n'
        )
        rows = parse_firmware_temperature_csv("VC-ESP32-01", csv_text)
        self.assertEqual(len(rows), 3)
        self.assertEqual(rows[0].payload["device_uptime_seconds"], 30)
        self.assertEqual(rows[2].payload["sensor_valid"], False)

        result = self.store.ingest_firmware_csv(
            "VC-ESP32-01", csv_text, received_at_iso="2026-12-14T12:00:00.000Z"
        )
        self.assertEqual(result["accepted"], 3)
        self.assertEqual(result["duplicates"], 0)

        # Retry same CSV -> idempotent duplicates
        retry = self.store.ingest_firmware_csv(
            "VC-ESP32-01", csv_text, received_at_iso="2026-12-14T12:00:10.000Z"
        )
        self.assertEqual(retry["accepted"], 0)
        self.assertEqual(retry["duplicates"], 3)

        events, total = self.store.query_events(device_id="VC-ESP32-01")
        self.assertEqual(total, 2)  # alert_high + sensor_fault
        event_types = {e["event_type"] for e in events}
        self.assertEqual(event_types, {"alert_high", "sensor_fault"})

    def test_idempotency_and_simulator_stale_and_seed(self) -> None:
        seeded = self.store.seed_simulated_fixtures(now_ms=1797242400000)
        self.assertGreater(seeded["inserted"], 5)
        self.assertEqual(seeded["duplicates"], 0)

        seeded_again = self.store.seed_simulated_fixtures(now_ms=1797242400000)
        self.assertEqual(seeded_again["inserted"], 0)
        self.assertEqual(seeded_again["duplicates"], seeded["inserted"])

        stale_res = self.store.simulate_stale_device("VC-SIM-01", 18, now_ms=1797242400000)
        self.assertIsNotNone(stale_res)
        assert stale_res is not None
        self.assertEqual(stale_res["status"]["operational_state"], "stale")
        self.assertTrue(stale_res["status"]["is_stale"])


class TestDeviceKeyAndSshPublicKeyAuth(unittest.TestCase):
    def setUp(self) -> None:
        self.store = TelemetryStore(":memory:", stale_threshold_seconds=300)

    def tearDown(self) -> None:
        self.store.close()

    def test_device_api_key_hash_and_hmac_and_ssh_pub_validation(self) -> None:
        raw_key = generate_device_api_key()
        hmac_secret = generate_hmac_secret()

        # Construct a synthetic structurally valid ssh-ed25519 public key blob (type + 32-byte pubkey)
        blob = b"\x00\x00\x00\x0bssh-ed25519\x00\x00\x00\x20" + (b"\x11" * 32)
        ssh_pub = f"ssh-ed25519 {base64.b64encode(blob).decode('ascii')} vc-esp32-01"
        validated = validate_ssh_ed25519_public_key(ssh_pub)
        self.assertTrue(validated.startswith("ssh-ed25519 "))

        self.store.upsert_device_credential(
            device_id="VC-ESP32-01",
            api_key_hash=hash_secret(raw_key),
            hmac_secret=hmac_secret,
            ssh_public_key=validated,
            label="Test ESP32",
        )

        self.assertEqual(self.store.find_device_by_api_key(raw_key), "VC-ESP32-01")
        self.assertIsNone(self.store.find_device_by_api_key("wrong-key"))

        body = b'{"device_id":"VC-ESP32-01","temperature_c":4.5}'
        sig = compute_hmac_signature(hmac_secret, body, nonce="42")
        self.assertTrue(verify_hmac_signature(hmac_secret, body, f"sha256={sig}", nonce="42"))
        self.assertFalse(verify_hmac_signature(hmac_secret, body, f"sha256={sig}", nonce="43"))

        self.assertTrue(self.store.revoke_device_credential("VC-ESP32-01"))
        self.assertIsNone(self.store.find_device_by_api_key(raw_key))


if __name__ == "__main__":
    unittest.main()
