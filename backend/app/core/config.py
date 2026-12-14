from __future__ import annotations

import os
from dataclasses import dataclass
from pathlib import Path

API_CONTRACT_VERSION = "1.0.0"
NOMINAL_TEMP_MIN_C = 2.0
NOMINAL_TEMP_MAX_C = 8.0
DEFAULT_STALE_THRESHOLD_SECONDS = 300
SENSOR_PHYSICAL_MIN_C = -55.0
SENSOR_PHYSICAL_MAX_C = 125.0
PROTOTYPE_DISCLAIMER = (
    "University Prototype — Complementary Monitor (Not a Certified Medical Device)"
)

REPO_ROOT = Path(__file__).resolve().parents[3]


def _load_dotenv_file(env_path: Path) -> None:
    """Minimal stdlib .env loader so config works with or without python-dotenv."""
    if not env_path.is_file():
        return
    for raw_line in env_path.read_text(encoding="utf-8").splitlines():
        line = raw_line.strip()
        if not line or line.startswith("#") or "=" not in line:
            continue
        key, value = line.split("=", 1)
        key = key.strip()
        value = value.strip().strip('"').strip("'")
        if key and key not in os.environ:
            os.environ[key] = value


def _parse_bool(raw: str | None, default: bool) -> bool:
    if raw is None or raw == "":
        return default
    return raw.strip().lower() in {"1", "true", "yes", "on"}


def _parse_int(raw: str | None, default: int, minimum: int = 1) -> int:
    if raw is None or raw == "":
        return default
    try:
        parsed = int(raw)
        return parsed if parsed >= minimum else default
    except ValueError:
        return default


@dataclass(frozen=True)
class Settings:
    node_env: str
    host: str
    port: int
    database_path: str
    ingest_api_key: str
    admin_api_key: str
    cors_origin: str
    cors_origin_regex: str | None
    stale_threshold_seconds: int
    simulator_enabled: bool
    auto_seed_on_empty: bool
    frontend_dist_dir: Path

    @property
    def cors_origins(self) -> list[str]:
        if self.cors_origin.strip() == "*":
            return ["*"]
        return [
            origin.strip().rstrip("/")
            for origin in self.cors_origin.split(",")
            if origin.strip()
        ]


def load_settings(env_file: Path | None = None) -> Settings:
    _load_dotenv_file(env_file or (REPO_ROOT / ".env"))

    node_env = os.environ.get("NODE_ENV", "development").strip() or "development"
    host = os.environ.get("HOST", "0.0.0.0").strip() or "0.0.0.0"
    port = _parse_int(os.environ.get("PORT"), 4000, minimum=1)

    raw_db = os.environ.get("DATABASE_PATH", "./data/vaccine-carrier.db").strip()
    if raw_db == ":memory:":
        database_path = ":memory:"
    else:
        db_path = Path(raw_db)
        if not db_path.is_absolute():
            db_path = (REPO_ROOT / db_path).resolve()
        database_path = str(db_path)

    ingest_api_key = os.environ.get(
        "INGEST_API_KEY", "local-dev-prototype-ingest-key-001"
    ).strip()
    if not ingest_api_key:
        raise RuntimeError("INGEST_API_KEY must be set and non-empty.")

    admin_api_key = os.environ.get("ADMIN_API_KEY", ingest_api_key).strip() or ingest_api_key
    cors_origin = os.environ.get("CORS_ORIGIN", "http://localhost:5173").strip() or "*"
    raw_cors_regex = os.environ.get("CORS_ORIGIN_REGEX", "").strip()
    cors_origin_regex = raw_cors_regex or None
    stale_threshold_seconds = _parse_int(
        os.environ.get("STALE_THRESHOLD_SECONDS"), DEFAULT_STALE_THRESHOLD_SECONDS, minimum=10
    )
    simulator_enabled = _parse_bool(os.environ.get("SIMULATOR_ENABLED"), node_env != "production")
    auto_seed_on_empty = _parse_bool(
        os.environ.get("AUTO_SEED_ON_EMPTY"), node_env == "development"
    )

    frontend_dist_dir = (REPO_ROOT / "frontend" / "dist").resolve()

    return Settings(
        node_env=node_env,
        host=host,
        port=port,
        database_path=database_path,
        ingest_api_key=ingest_api_key,
        admin_api_key=admin_api_key,
        cors_origin=cors_origin,
        cors_origin_regex=cors_origin_regex,
        stale_threshold_seconds=stale_threshold_seconds,
        simulator_enabled=simulator_enabled,
        auto_seed_on_empty=auto_seed_on_empty,
        frontend_dist_dir=frontend_dist_dir,
    )
