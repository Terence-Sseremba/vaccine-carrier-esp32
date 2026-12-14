from __future__ import annotations

from collections.abc import Callable
from fastapi import Depends, Header, HTTPException, Request, status

from backend.app.core.config import Settings
from backend.app.core.security import (
    AuthContext,
    constant_time_equals,
    extract_api_key,
    verify_hmac_signature,
    verify_ssh_ed25519_signature,
)
from backend.app.db.store import TelemetryStore


def get_settings(request: Request) -> Settings:
    return request.app.state.settings


def get_store(request: Request) -> TelemetryStore:
    return request.app.state.store


def get_now_ms(request: Request) -> int:
    clock: Callable[[], int] = request.app.state.clock
    return clock()


async def require_ingest_auth(
    request: Request,
    authorization: str | None = Header(default=None),
    x_api_key: str | None = Header(default=None, alias="X-API-Key"),
    x_device_id: str | None = Header(default=None, alias="X-Device-Id"),
    x_device_signature: str | None = Header(default=None, alias="X-Device-Signature"),
    x_device_nonce: str | None = Header(default="", alias="X-Device-Nonce"),
    settings: Settings = Depends(get_settings),
    store: TelemetryStore = Depends(get_store),
) -> AuthContext:
    """Authenticate an ESP32 device or Milestone 1 simulator client.

    Supported methods:
      1. Signed request (`X-Device-Id` + `X-Device-Signature` via HMAC-SHA256 or Ed25519 SSH public key)
      2. Per-device API key (`X-API-Key` or `Authorization: Bearer`) matched by SHA-256 hash in SQLite
      3. Shared prototype `INGEST_API_KEY` (`X-API-Key` or `Authorization: Bearer`)
    """
    if x_device_id and x_device_signature:
        cred = store.get_device_credential_record(x_device_id.strip())
        if cred:
            raw_body = await request.body()
            nonce = (x_device_nonce or "").strip()
            sig = x_device_signature.strip()
            if sig.lower().startswith("ed25519="):
                ssh_pub = cred.get("ssh_public_key")
                if ssh_pub and verify_ssh_ed25519_signature(ssh_pub, raw_body, sig, nonce=nonce):
                    return AuthContext(method="device_ed25519", device_id=cred["device_id"])
            else:
                hmac_secret = cred.get("hmac_secret")
                if hmac_secret and verify_hmac_signature(hmac_secret, raw_body, sig, nonce=nonce):
                    return AuthContext(method="device_hmac", device_id=cred["device_id"])

        raise HTTPException(
            status_code=status.HTTP_401_UNAUTHORIZED,
            detail={
                "error": "unauthorized",
                "message": "Invalid device signature or inactive device credential.",
            },
        )

    provided_key = extract_api_key(authorization, x_api_key)
    if provided_key:
        matched_device = store.find_device_by_api_key(provided_key)
        if matched_device:
            return AuthContext(method="device_api_key", device_id=matched_device)
        if constant_time_equals(provided_key, settings.ingest_api_key):
            return AuthContext(method="shared_ingest_key", device_id=None)

    raise HTTPException(
        status_code=status.HTTP_401_UNAUTHORIZED,
        detail={
            "error": "unauthorized",
            "message": (
                "Valid API key required via Authorization: Bearer <key>, X-API-Key, "
                "or signed X-Device-Id + X-Device-Signature headers."
            ),
        },
    )


def require_admin_auth(
    authorization: str | None = Header(default=None),
    x_api_key: str | None = Header(default=None, alias="X-API-Key"),
    settings: Settings = Depends(get_settings),
) -> None:
    provided = extract_api_key(authorization, x_api_key)
    if not constant_time_equals(provided, settings.admin_api_key):
        raise HTTPException(
            status_code=status.HTTP_401_UNAUTHORIZED,
            detail={
                "error": "unauthorized",
                "message": "Valid admin API key required to manage device credentials.",
            },
        )


def enforce_device_binding(auth: AuthContext, target_device_id: str) -> None:
    if auth.device_id is not None and auth.device_id != target_device_id:
        raise HTTPException(
            status_code=status.HTTP_403_FORBIDDEN,
            detail={
                "error": "device_id_mismatch",
                "message": (
                    f"Credential is bound to device '{auth.device_id}' and cannot "
                    f"submit telemetry for '{target_device_id}'."
                ),
            },
        )
