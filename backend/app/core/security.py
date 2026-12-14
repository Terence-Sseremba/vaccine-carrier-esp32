from __future__ import annotations

import base64
import hashlib
import hmac
import secrets
from dataclasses import dataclass


def hash_secret(raw_secret: str) -> str:
    """Return hex SHA-256 digest of an API key for storage without plaintext."""
    return hashlib.sha256(raw_secret.encode("utf-8")).hexdigest()


def constant_time_equals(provided: str | None, expected: str | None) -> bool:
    if not provided or not expected:
        return False
    return hmac.compare_digest(provided.encode("utf-8"), expected.encode("utf-8"))


def extract_api_key(authorization: str | None, x_api_key: str | None) -> str | None:
    if authorization:
        parts = authorization.strip().split(None, 1)
        if len(parts) == 2 and parts[0].lower() == "bearer" and parts[1].strip():
            return parts[1].strip()
    if x_api_key and x_api_key.strip():
        return x_api_key.strip()
    return None


def generate_device_api_key(prefix: str = "vcdev") -> str:
    return f"{prefix}_{secrets.token_urlsafe(32)}"


def generate_hmac_secret() -> str:
    return secrets.token_hex(32)


def compute_hmac_signature(hmac_secret: str, payload_bytes: bytes, nonce: str = "") -> str:
    """Compute hex HMAC-SHA256 over optional nonce + raw request body.

    ESP32 devices can compute the exact same signature with built-in mbedTLS
    (`mbedtls_md_hmac` with SHA-256) before sending HTTPS POST /api/v1/telemetry.
    """
    message = f"{nonce}.".encode("utf-8") + payload_bytes if nonce else payload_bytes
    return hmac.new(hmac_secret.encode("utf-8"), message, hashlib.sha256).hexdigest()


def verify_hmac_signature(
    hmac_secret: str, payload_bytes: bytes, provided_signature: str, nonce: str = ""
) -> bool:
    sig = provided_signature.strip()
    if sig.lower().startswith("sha256="):
        sig = sig[7:].strip()
    expected = compute_hmac_signature(hmac_secret, payload_bytes, nonce=nonce)
    return constant_time_equals(sig.lower(), expected.lower())


def validate_ssh_ed25519_public_key(public_key_line: str) -> str:
    """Validate an OpenSSH Ed25519 public key line (`ssh-ed25519 AAAA... [comment]`).

    Only PUBLIC keys are ever accepted or stored by the backend — private keys
    must remain exclusively on the device or provisioning host.
    """
    cleaned = public_key_line.strip()
    parts = cleaned.split()
    if len(parts) < 2 or parts[0] != "ssh-ed25519":
        raise ValueError("Public key must be in OpenSSH Ed25519 format (`ssh-ed25519 <base64>`).")
    try:
        blob = base64.b64decode(parts[1], validate=True)
    except Exception as exc:
        raise ValueError("Invalid base64 encoding in ssh-ed25519 public key.") from exc
    if not blob.startswith(b"\x00\x00\x00\x0bssh-ed25519"):
        raise ValueError("Key blob header does not match ssh-ed25519.")
    return " ".join(parts[:3]) if len(parts) >= 3 else " ".join(parts[:2])


def verify_ssh_ed25519_signature(
    ssh_public_key_line: str, payload_bytes: bytes, provided_signature: str, nonce: str = ""
) -> bool:
    """Verify an Ed25519 signature using a registered OpenSSH public key.

    Expected header value: `ed25519=<base64-signature>` (or raw base64).
    Requires `cryptography` package at runtime.
    """
    try:
        from cryptography.hazmat.primitives.asymmetric.ed25519 import Ed25519PublicKey
        from cryptography.hazmat.primitives.serialization import load_ssh_public_key
    except ImportError as exc:
        raise RuntimeError(
            "Ed25519 public-key verification requires the `cryptography` package."
        ) from exc

    sig = provided_signature.strip()
    if sig.lower().startswith("ed25519="):
        sig = sig[8:].strip()
    try:
        sig_bytes = base64.b64decode(sig, validate=True)
        pub_key = load_ssh_public_key(ssh_public_key_line.encode("utf-8"))
        if not isinstance(pub_key, Ed25519PublicKey):
            return False
        message = f"{nonce}.".encode("utf-8") + payload_bytes if nonce else payload_bytes
        pub_key.verify(sig_bytes, message)
        return True
    except Exception:
        return False


@dataclass(frozen=True)
class AuthContext:
    method: str  # "shared_ingest_key" | "device_api_key" | "device_hmac" | "device_ed25519"
    device_id: str | None = None
