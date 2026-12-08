# Engineering knowledge index

Record status: S3 working documentation, pending owner review.
Last reviewed: 2026-12-08 against main/tree below; no firmware changes in S3.

## Baseline and retrieval

- Accepted main: `08b8f3401af54d44561a8b4581ed8ab00ebd8f61`.
- Tree: `a1aa0b89246387d78cd98efe57557817f1de7083`.
- [Standing safeguards](../../AGENTS.md) apply without optional skill activation.
- For a subsystem change: read its regression and decision, inspect current
  source/tests, check the evidence revision, identify reintroduction risks, then
  choose appropriate fresh verification. Do not rely on previous conversations.
- [Regressions](REGRESSIONS.md): REG-SENSOR-001, REG-OLED-001.
- [Decisions](DECISIONS.md): DEC-SENSOR-001, DEC-OLED-001.
- [Milestones and evidence](MILESTONES.md): historical runs/builds and authority.
- [S3 scope](../superpowers/specs/S3-VC-KNOWLEDGE-PILOT-design.md) and
  [plan](../superpowers/plans/S3-VC-KNOWLEDGE-PILOT-plan.md) apply only to this pilot.

## Current subsystem map

| Subsystem | Source / tests | State and protected limits |
|---|---|---|
| Classification and alerts | [logic](../../include/logic.h), [tests](../../test/test_logic.cpp), [configuration](../../include/config.h) | Integrated; inclusive 2-8 C, explicit invalid readings, 60 s abnormal reminder |
| SMS policy | [policy](../../include/sms_policy.h), [tests](../../test/test_sms_policy.cpp) | Integrated policy events; five-minute reminders, recovery and finite outbox; events are not transmission |
| SIM800L | [transport](../../include/sms_transport.h), [protocol](../../include/sim800_protocol.h), [UART](../../src/sim800_uart.cpp), [tests](../../test/test_sim800_transport.cpp) | Integrated conditionally on local configuration; ambiguity is not delivery; no uncontrolled retry after payload |
| Logging core | [core](../../include/logging_core.h), [tests](../../test/test_logging.cpp) | Routine interval 30 s, finite prioritized queue and fail-closed sequence exhaustion; RAM is volatile |
| Logging coordinator | [coordinator](../../include/logging_coordinator.h), [tests](../../test/test_logging_coordinator.cpp) | Integrated; production [main](../../src/main.cpp) uses UnavailableSink, not a physical backend |
| CSV adapter | [adapter](../../include/csv_storage_sink.h), [storage contract](../../include/file_storage.h), [tests](../../test/test_csv_storage_sink.cpp), [fake](../../test/fake_file_storage.h) | Host-tested software module; preserve exclusive lease, continuity tokens, partial-write protection and queue retention; no SD backend |
| Isolated FatFs prototype | [backend](../../include/fatfs_file_storage.h), [D2 contract/evidence](../FATFS_BACKEND.md), [tests](../../test/test_fatfs_file_storage.cpp) | D2 local candidate, not production integration; injected-I/O host pass, existing regression execution limited by Windows; native target/physical validation not performed |
| Sensor timing | [shared gate](../../include/sensor_conversion_timing.h), [tests](../../test/test_sensor_conversion_timing.cpp) | Integrated; REG-SENSOR-001 protects post-request wait and fresh clock |
| OLED | [shared policy](../../include/oled_availability.h), [tests](../../test/test_oled_availability.cpp) | Integrated; REG-OLED-001 separates ACK/init from rendering |
| Hardware | [handoff](../SCHEMATIC_HANDOFF.md), [board declarations](../../platformio.ini) | Provisional board/GPIO/power; physical validation NOT PERFORMED for sensor/OLED milestones |

The accepted B2 firmware has historical compilation evidence and eight-suite
remote host passes. Host suites do not execute Arduino setup/loop or establish
physical peripheral behavior. Buzzer, Wi-Fi and voice calls remain deferred.

## Verification navigation

[Host C++ tests](../../.github/workflows/host-tests.yml) is the command source:
eight compile-and-run steps, assertions enabled, Ubuntu runner, feature/** push
and existing pull_request triggers. [PlatformIO](../../platformio.ini) specifies
esp32dev/Arduino and existing dependency declarations. Do not install/update tools
or execute builds merely to answer a documentation question.

Use PASS, FAIL, BLOCKED, PENDING, NOT PERFORMED, NOT APPLICABLE or NOT VERIFIED with
evidence scope. Keep original authorization, implementation, software verification,
formal acceptance, PR creation, merge, later baseline recognition and physical
validation separate. Integration alone does not prove original approval rationale.

## Existing document drift and deferred migration

- [README](../../README.md) still describes a starter, lists buzzer output and
  excludes implemented SMS/buffering capabilities. It is not the current feature
  inventory. A separately authorized edit should update the overview and link here.
- [LOGGING_CORE](../LOGGING_CORE.md), H1-R2 validation status, preserves genuine
  Windows failure history but still says no H1 runtime pass. Later suites passed
  on B1/B2 revisions; do not relabel earlier blocked executions as passed or claim
  the later revision is the exact original H1 revision without checking it.
- [SCHEMATIC_HANDOFF](../SCHEMATIC_HANDOFF.md) correctly separates B1's blocked
  phase and later remote outcome. Its OLED section ends at the initial blocked
  phase. [B2 evidence](MILESTONES.md#vc-007b2) supplies the later passes and PR9
  integration without rewriting that historical event.
- Those three existing files are intentionally unchanged during S3. Future
  corrections should append/label later outcomes and preserve original failures.

## Maintenance

Keep records small and linked. Add a regression for a consequential historical
bug/non-obvious protection, not every implementation detail. IDs are stable;
mark suspected defects and unresolved risks separately from confirmed defects.
Changing relevant source/tests/dependencies, a protected invariant, evidence or
acceptance triggers review. Record the last-reviewed revision; historical results
never become current merely because a document was reread. Supersede with an ID
and reason; preserve the old decision and evidence. Raw logs/credentials do not
belong here. INDEX holds the short architecture map; existing logging/hardware
documents retain their detailed contracts.

S2 was accepted with telemetry, duplicate-count and external-workspace identity
limits. Neither this index nor the optional profile proves technical isolation.
