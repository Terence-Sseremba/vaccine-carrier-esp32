#!/usr/bin/env python3
"""Seed Milestone 1 simulated telemetry fixtures into the SQLite database."""

from __future__ import annotations

import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from backend.app.core.config import load_settings  # noqa: E402
from backend.app.db.store import TelemetryStore  # noqa: E402


def main() -> None:
    settings = load_settings()
    store = TelemetryStore(settings.database_path, settings.stale_threshold_seconds)
    try:
        result = store.seed_simulated_fixtures()
        print(
            f"Seeded simulated fixtures into {settings.database_path}: "
            f"{result['inserted']} inserted, {result['duplicates']} already present."
        )
    finally:
        store.close()


if __name__ == "__main__":
    main()
