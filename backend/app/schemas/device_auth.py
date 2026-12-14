from __future__ import annotations

import re

from pydantic import BaseModel, ConfigDict, Field, field_validator

from backend.app.core.security import validate_ssh_ed25519_public_key

IDENTIFIER_RE = re.compile(r"^[A-Za-z0-9_-]{3,64}$")


class RegisterDeviceCredentialRequest(BaseModel):
    """Register or rotate authentication keys for a physical ESP32 device.

    Generates a per-device API key and optional HMAC-SHA256 secret on the backend,
    and optionally stores an OpenSSH Ed25519 *public* key (`ssh-ed25519 ...`).
    """

    model_config = ConfigDict(extra="forbid", str_strip_whitespace=True)

    label: str | None = Field(default=None, max_length=120)
    enable_hmac: bool = True
    ssh_public_key: str | None = Field(default=None, max_length=1024)

    @field_validator("ssh_public_key")
    @classmethod
    def _validate_ssh_key(cls, value: str | None) -> str | None:
        if value is None or value == "":
            return None
        return validate_ssh_ed25519_public_key(value)


class DeviceCredentialPublicView(BaseModel):
    device_id: str
    label: str | None
    is_active: bool
    has_api_key: bool
    has_hmac_secret: bool
    has_ssh_public_key: bool
    ssh_public_key: str | None
    created_at: str
    rotated_at: str


class ProvisionedDeviceCredentialResponse(BaseModel):
    """Returned ONCE on registration/rotation so the operator can flash the ESP32 config."""

    status: str = "provisioned"
    warning: str = (
        "Store these credentials in a Git-ignored local config file. "
        "The raw API key is not stored on the server and will not be shown again."
    )
    device_id: str
    api_key: str
    hmac_secret: str | None
    credential: DeviceCredentialPublicView
