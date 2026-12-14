#!/usr/bin/env python3
"""Provision per-device ESP32 credentials (API key, HMAC secret, optional Ed25519 SSH public key).

Usage:
  python3 backend/scripts/provision_device_key.py --device-id VC-ESP32-01 --label "Carrier #1"
  python3 backend/scripts/provision_device_key.py \\
    --device-id VC-ESP32-01 --generate-ed25519-dir ./data/device-keys
  python3 backend/scripts/provision_device_key.py \\
    --device-id VC-ESP32-01 --ssh-pub-key ~/.ssh/esp32_01.pub

Security notes:
  - Only the SHA-256 hash of the API key and the *public* Ed25519 key are stored in SQLite.
  - Keep generated local files (`local_backend_config.h` and Ed25519 private keys) Git-ignored.
"""

from __future__ import annotations

import argparse
import shutil
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
if str(REPO_ROOT) not in sys.path:
    sys.path.insert(0, str(REPO_ROOT))

from backend.app.core.config import load_settings  # noqa: E402
from backend.app.core.security import (  # noqa: E402
    generate_device_api_key,
    generate_hmac_secret,
    hash_secret,
    validate_ssh_ed25519_public_key,
)
from backend.app.db.store import TelemetryStore  # noqa: E402


def _generate_ed25519_keypair(device_id: str, out_dir: Path) -> tuple[Path, str]:
    ssh_keygen = shutil.which("ssh-keygen")
    if not ssh_keygen:
        raise RuntimeError(
            "`ssh-keygen` not found on PATH. Install OpenSSH or pass --ssh-pub-key <file.pub>."
        )
    out_dir.mkdir(parents=True, exist_ok=True)
    key_path = out_dir / f"{device_id}_ed25519"
    pub_path = out_dir / f"{device_id}_ed25519.pub"
    if key_path.exists() or pub_path.exists():
        raise RuntimeError(
            f"Key files already exist at {key_path}. Remove them first or choose a new directory."
        )
    subprocess.run(
        [
            ssh_keygen,
            "-t",
            "ed25519",
            "-N",
            "",
            "-C",
            f"{device_id}@vaccine-carrier",
            "-f",
            str(key_path),
        ],
        check=True,
        stdout=subprocess.DEVNULL,
    )
    pub_line = validate_ssh_ed25519_public_key(pub_path.read_text(encoding="utf-8"))
    return key_path, pub_line


def _render_cpp_header(
    device_id: str,
    backend_url: str,
    api_key: str,
    hmac_secret: str,
) -> str:
    return (
        "#pragma once\n"
        "// AUTO-GENERATED — DO NOT COMMIT THIS FILE TO GIT.\n"
        "// Place in firmware/include/local_backend_config.h (Git-ignored).\n"
        f'#define BACKEND_API_URL "{backend_url}"\n'
        f'#define BACKEND_DEVICE_ID "{device_id}"\n'
        f'#define BACKEND_API_KEY "{api_key}"\n'
        f'#define BACKEND_HMAC_SECRET "{hmac_secret}"\n'
    )


def main() -> None:
    parser = argparse.ArgumentParser(description="Provision ESP32 credentials for FastAPI backend.")
    parser.add_argument("--device-id", required=True, help="Device ID (e.g. VC-ESP32-01)")
    parser.add_argument("--label", default="", help="Human-readable label for this carrier")
    parser.add_argument(
        "--backend-url",
        default="https://your-backend-host/api/v1/telemetry",
        help="Target HTTPS telemetry endpoint for generated C++ header snippet",
    )
    parser.add_argument(
        "--ssh-pub-key",
        type=Path,
        default=None,
        help="Path to an existing OpenSSH Ed25519 .pub file to register for signed device uploads",
    )
    parser.add_argument(
        "--generate-ed25519-dir",
        type=Path,
        default=None,
        help=(
            "Optional Git-ignored directory (e.g. ./data/device-keys) "
            "to generate a new Ed25519 keypair"
        ),
    )
    parser.add_argument(
        "--write-header",
        type=Path,
        default=None,
        help="Optional path to write Git-ignored local_backend_config.h",
    )
    args = parser.parse_args()

    ssh_public_key: str | None = None
    generated_private_path: Path | None = None

    if args.ssh_pub_key and args.generate_ed25519_dir:
        raise SystemExit("Use either --ssh-pub-key or --generate-ed25519-dir, not both.")

    if args.ssh_pub_key:
        ssh_public_key = validate_ssh_ed25519_public_key(
            args.ssh_pub_key.read_text(encoding="utf-8")
        )
    elif args.generate_ed25519_dir:
        generated_private_path, ssh_public_key = _generate_ed25519_keypair(
            args.device_id, args.generate_ed25519_dir
        )

    raw_api_key = generate_device_api_key()
    hmac_secret = generate_hmac_secret()

    settings = load_settings()
    store = TelemetryStore(settings.database_path, settings.stale_threshold_seconds)
    try:
        cred = store.upsert_device_credential(
            device_id=args.device_id,
            api_key_hash=hash_secret(raw_api_key),
            hmac_secret=hmac_secret,
            ssh_public_key=ssh_public_key,
            label=args.label or None,
        )
    finally:
        store.close()

    header_content = _render_cpp_header(
        device_id=args.device_id,
        backend_url=args.backend_url,
        api_key=raw_api_key,
        hmac_secret=hmac_secret,
    )

    if args.write_header:
        args.write_header.parent.mkdir(parents=True, exist_ok=True)
        args.write_header.write_text(header_content, encoding="utf-8")
        print(f"Wrote Git-ignored C++ config header to: {args.write_header}")

    print("\n=== Provisioned ESP32 Device Credential ===")
    print(f"Device ID      : {cred['device_id']}")
    print(f"Database       : {settings.database_path}")
    print(f"API Key (once) : {raw_api_key}")
    print(f"HMAC Secret    : {hmac_secret}")
    if ssh_public_key:
        print(f"Ed25519 Public : {ssh_public_key}")
    if generated_private_path:
        print(f"Ed25519 Private: {generated_private_path}  (KEEP PRIVATE — NEVER COMMIT)")
    print("\n--- local_backend_config.h snippet (DO NOT COMMIT) ---")
    print(header_content)


if __name__ == "__main__":
    main()
