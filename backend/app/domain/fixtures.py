from __future__ import annotations

from dataclasses import dataclass

DEFAULT_SIMULATED_DEVICES: dict[str, str] = {
    "VC-SIM-01": "VC-SIM-01 (WHO PQS-E004)",
    "VC-SIM-02": "VC-SIM-02 (Field Unit B)",
}


def resolve_display_name(device_id: str) -> str:
    return DEFAULT_SIMULATED_DEVICES.get(device_id, device_id)


@dataclass(frozen=True)
class SeedFixtureEntry:
    minutes_ago: int
    payload: dict


def get_seed_fixtures() -> list[SeedFixtureEntry]:
    """Deterministic Milestone 1 simulated dataset mirroring shared/src/fixtures.ts."""
    return [
        SeedFixtureEntry(
            minutes_ago=90,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 401,
                "device_uptime_seconds": 2675,
                "sensor_valid": True,
                "temperature_c": 4.7,
                "event_type": "periodic_reading",
                "data_source": "simulated",
                "notes": "Simulated baseline reading within nominal 2–8 °C range",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=84,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 402,
                "device_uptime_seconds": 3035,
                "sensor_valid": True,
                "temperature_c": 5.0,
                "event_type": "periodic_reading",
                "data_source": "simulated",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=78,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 403,
                "device_uptime_seconds": 3395,
                "sensor_valid": True,
                "temperature_c": 1.8,
                "event_type": "alert_low",
                "data_source": "simulated",
                "notes": "Simulated cold excursion below 2.0 °C threshold",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=74,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 404,
                "device_uptime_seconds": 3635,
                "sensor_valid": True,
                "temperature_c": 1.4,
                "event_type": "alert_low",
                "data_source": "simulated",
                "notes": "Simulated freeze risk persists",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=68,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 405,
                "device_uptime_seconds": 3995,
                "sensor_valid": True,
                "temperature_c": 3.6,
                "event_type": "recovery",
                "data_source": "simulated",
                "notes": "Simulated recovery back inside 2–8 °C nominal range",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=60,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 407,
                "device_uptime_seconds": 4475,
                "sensor_valid": True,
                "temperature_c": 5.6,
                "event_type": "periodic_reading",
                "data_source": "simulated",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=52,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 409,
                "device_uptime_seconds": 4955,
                "sensor_valid": True,
                "temperature_c": 9.2,
                "event_type": "alert_high",
                "data_source": "simulated",
                "notes": "Simulated heat excursion above 8.0 °C threshold",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=44,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 411,
                "device_uptime_seconds": 5435,
                "sensor_valid": True,
                "temperature_c": 6.0,
                "event_type": "recovery",
                "data_source": "simulated",
                "notes": "Simulated thermal recovery after lid seal check",
            },
        ),
        # 14-minute simulated connectivity / stale gap between 44m ago and 30m ago
        SeedFixtureEntry(
            minutes_ago=30,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 413,
                "device_uptime_seconds": 6275,
                "sensor_valid": True,
                "temperature_c": 5.2,
                "event_type": "periodic_reading",
                "data_source": "simulated",
                "notes": "Simulated packet received after 14m connectivity gap",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=22,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 415,
                "device_uptime_seconds": 6755,
                "sensor_valid": False,
                "temperature_c": None,
                "raw_temperature_c": 99.9,
                "event_type": "sensor_fault",
                "data_source": "simulated",
                "notes": "Simulated DS18B20 CRC/probe disconnect fault",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=14,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 416,
                "device_uptime_seconds": 7235,
                "sensor_valid": True,
                "temperature_c": 4.9,
                "event_type": "recovery",
                "data_source": "simulated",
                "notes": "Simulated sensor recovered after probe reseat",
            },
        ),
        SeedFixtureEntry(
            minutes_ago=2,
            payload={
                "device_id": "VC-SIM-01",
                "boot_session_id": "BOOT-89A4",
                "sequence_number": 418,
                "device_uptime_seconds": 8075,
                "sensor_valid": True,
                "temperature_c": 4.6,
                "event_type": "periodic_reading",
                "data_source": "simulated",
                "notes": "Simulated nominal reading",
            },
        ),
        # VC-SIM-02 — secondary simulated field unit (pre-aged to stale for demo contrast)
        SeedFixtureEntry(
            minutes_ago=24,
            payload={
                "device_id": "VC-SIM-02",
                "boot_session_id": "BOOT-42C1",
                "sequence_number": 108,
                "device_uptime_seconds": 4120,
                "sensor_valid": True,
                "temperature_c": 5.3,
                "event_type": "periodic_reading",
                "data_source": "simulated",
                "notes": "Simulated secondary field unit baseline",
            },
        ),
    ]
