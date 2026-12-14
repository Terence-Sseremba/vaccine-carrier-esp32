## Summary

<!-- Concise summary of what this PR changes and why -->

## Affected Areas

- [ ] Frontend (`frontend/`)
- [ ] Backend API (`backend/`)
- [ ] Firmware (`firmware/`)
- [ ] Shared contract / state logic (`shared/`)
- [ ] Tests (`tests/`)
- [ ] CI / Tooling (`.github/`, `scripts/`)
- [ ] Documentation (`README.md`, `docs/`)

## UI Screenshots (if applicable)

<!-- Attach desktop & mobile screenshots for UI changes -->

## Verification & Test Commands

```bash
npm run security:check
npm run format:check
npm run lint
npm run typecheck
npm test
npm run build
```

- **Test results:**
- **CI run link:**

## Proposed API Contract Changes

- [ ] None
- [ ] Yes — details in `docs/api-contract-v1.md` (requires review before firmware integration)

## Known Limitations & Scope Notes

- Prototype uses simulated device data only (`data_source: "simulated"`).
- Does **not** replace local OLED, GSM/SMS, or SD-card alerts.
