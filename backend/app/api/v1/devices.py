from __future__ import annotations

import re

from fastapi import APIRouter, Depends, HTTPException, status

from backend.app.api.deps import get_now_ms, get_store, require_admin_auth
from backend.app.core.config import API_CONTRACT_VERSION
from backend.app.core.security import (
    generate_device_api_key,
    generate_hmac_secret,
    hash_secret,
)
from backend.app.db.store import TelemetryStore
from backend.app.domain.state import utc_now_iso
from backend.app.schemas.device_auth import (
    DeviceCredentialPublicView,
    ProvisionedDeviceCredentialResponse,
    RegisterDeviceCredentialRequest,
)

IDENTIFIER_RE = re.compile(r"^[A-Za-z0-9_-]{3,64}$")

router = APIRouter(prefix="/devices", tags=["devices"])


@router.get("")
def list_devices(
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    devices = store.list_devices(now_ms=now_ms)
    return {
        "items": devices,
        "total": len(devices),
        "server_time": utc_now_iso(now_ms),
        "contract_version": API_CONTRACT_VERSION,
    }


@router.get("/credentials", dependencies=[Depends(require_admin_auth)])
def list_device_credentials(
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    items = store.list_device_credentials()
    return {
        "items": items,
        "total": len(items),
        "server_time": utc_now_iso(now_ms),
    }


@router.get("/{device_id}/status")
def get_device_status(
    device_id: str,
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> dict:
    result = store.get_device_status(device_id, now_ms=now_ms)
    if not result:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail={
                "error": "device_not_found",
                "message": f"No telemetry records found for device '{device_id}'.",
            },
        )
    return result


@router.post(
    "/{device_id}/credentials",
    status_code=status.HTTP_201_CREATED,
    dependencies=[Depends(require_admin_auth)],
    response_model=ProvisionedDeviceCredentialResponse,
)
def register_or_rotate_device_credential(
    device_id: str,
    body: RegisterDeviceCredentialRequest,
    store: TelemetryStore = Depends(get_store),
    now_ms: int = Depends(get_now_ms),
) -> ProvisionedDeviceCredentialResponse:
    if not IDENTIFIER_RE.match(device_id):
        raise HTTPException(
            status_code=status.HTTP_400_BAD_REQUEST,
            detail={
                "error": "validation_error",
                "message": (
                    "device_id must be 3-64 characters using letters, numbers, "
                    "hyphens, or underscores."
                ),
            },
        )

    raw_api_key = generate_device_api_key()
    hmac_secret = generate_hmac_secret() if body.enable_hmac else None
    cred = store.upsert_device_credential(
        device_id=device_id,
        api_key_hash=hash_secret(raw_api_key),
        hmac_secret=hmac_secret,
        ssh_public_key=body.ssh_public_key,
        label=body.label,
        now_iso=utc_now_iso(now_ms),
    )
    return ProvisionedDeviceCredentialResponse(
        device_id=device_id,
        api_key=raw_api_key,
        hmac_secret=hmac_secret,
        credential=DeviceCredentialPublicView(**cred),
    )


@router.delete(
    "/{device_id}/credentials",
    dependencies=[Depends(require_admin_auth)],
)
def revoke_device_credential(
    device_id: str,
    store: TelemetryStore = Depends(get_store),
) -> dict:
    revoked = store.revoke_device_credential(device_id)
    if not revoked:
        raise HTTPException(
            status_code=status.HTTP_404_NOT_FOUND,
            detail={
                "error": "credential_not_found",
                "message": f"No active credential found for device '{device_id}'.",
            },
        )
    return {"status": "revoked", "device_id": device_id}
