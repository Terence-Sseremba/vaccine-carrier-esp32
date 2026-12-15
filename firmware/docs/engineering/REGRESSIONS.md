# Regression register

Record revision: 1. S3 records pending owner review; underlying corrections are
integrated in the accepted baseline. [Evidence](MILESTONES.md) supplies full revision
and provenance fields; [decisions](DECISIONS.md) records the implementation choices.

## Record convention

Use stable ID, subsystem/milestone, problem class, cause, correction/invariant,
production/tests, coverage class, verified revisions, evidence, physical status,
limitations/reintroduction triggers, related decision and last-reviewed revision.
Separate confirmed defect, suspected defect, unresolved risk, proposed protection
and integrated protection. Supersession preserves the prior ID and gives a reason.

## REG-SENSOR-001

Title: preserve the full post-request conversion interval.
Subsystem: sensor. Milestones: VC-007B1 / VC-007B1-V1.
Problem class: confirmed software timing defect; physical early-read behavior was
not measured. Protection: integrated; record acceptance pending S3 review.

### Problem, cause and correction

At [previous main](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/blob/27d889562b40eaacbc8e424b1119f8827fbeac63/src/main.cpp),
the loop clock preceded rediscovery/request work and was reused as conversion
start. That work could consume the intended 750 ms interval. Merely using a new
start against the stale loop clock would introduce unsigned underflow.

[SensorConversionTiming](../../include/sensor_conversion_timing.h) calls the
request, captures a fresh post-return clock, and reads another live clock in
takeReady. [Production](../../src/main.cpp) directly uses the shared gate.

Protected invariants: full 750 ms software wait after request return; no overlap
or restart of pending conversion; one-time readiness consumption; ordinary uint32
rollover; rediscovery precedes a new conversion; asynchronous acquisition and the
existing two-second scheduling condition remain. A delayed operation can affect
wall-clock cadence; this is not a guarantee of exact physical two-second sampling.

### Regression and coverage

[test_sensor_conversion_timing.cpp](../../test/test_sensor_conversion_timing.cpp):

| Function | Evidence class / protected behavior |
|---|---|
| normalAndBoundaries | Direct shared gate: no readiness before 750 ms; exact/after boundary; single consumption |
| delayedDiscoveryAndStaleLoopTime | Shared gate plus synthetic caller delay: start 1160, reject 1750/1909, accept 1910; arithmetic exposes old anchor and stale-clock hazards |
| delayedRequestAndInitialAcquisition | Direct gate: request delay excluded from wait; no initial stale consumption |
| faultAndFreshRecovery | Shared gate with modeled classification/recovery; not actual sensor rediscovery |
| rollover | Direct gate: ordinary wrap and request crossing wrap |
| lifecycleAndCadence | Direct lifecycle plus modeled two-second condition; refused overlap cannot move anchor |

Current source inspection confirms setWaitForConversion(false), rediscovery before
fresh request and fresh readiness clock. Tests do not execute Arduino setup/loop.
The timing header/tests, config and PlatformIO declarations match B1 in current
main; B2's production diff concerns OLED, not acquisition logic.

### Revision and evidence

- Feature: `cb0063f8f19f6a35d610400293bfb70f453ce887`.
- Merge: `482feaa59c13edb1aaa9498b2413671cbd1b3f22`.
- Tree: `c45c21dfac58facc103da595d865ce14a299559c`.
- [B1 milestone](MILESTONES.md#vc-007b1): historical seven-suite push/PR execution
  PASS; local launch BLOCKED phase remains; historical reported build PASS.
- Physical sensor validation: **NOT PERFORMED**. No verified RED-to-GREEN claim.

Limits: synthetic elapsed time is not sensor accuracy, electrical conversion
success or measured responsiveness. Ordinary modulo timing assumes the caller
does not miss a complete wrap. The post-request anchor does not prove the physical
request succeeded; existing invalid-reading policy remains necessary.

Reintroduction triggers: move timestamp before request, pass cached clock, reset
pending state, duplicate consume, read a scratchpad immediately after rediscovery,
or change scheduling without checking the regression. Related: DEC-SENSOR-001.
Last reviewed: 2026-12-08 at `08b8f3401af54d44561a8b4581ed8ab00ebd8f61`.
Supersedes/superseded by: none.

## REG-OLED-001

Title: separate OLED availability evidence from rendering.
Subsystem: oled. Milestone: VC-007B2 and remote verification.
Problem class: confirmed diagnostic gap, not a measured physical panel failure.
Protection: integrated; record acceptance pending S3 review.

### Problem, cause and correction

Before B2, display.begin() decided oledPresent. The installed-library assessment
in [handoff](../SCHEMATIC_HANDOFF.md) reports SSD1306 2.5.17 initialization can
succeed without address ACK, and display() returns void/discards transfer results.
This is version-specific source assessment, not rendering evidence.

[OledAvailability](../../include/oled_availability.h) owns policy; [main](../../src/main.cpp)
keeps hardware calls external. Unknown disallows drawing. Probe failure gives
Unavailable; ACK plus failed initialization gives InitFailed; ACK plus accepted
initialization gives Ready. Ready means these checks passed, not visible output.

Wire initialization uses existing pins; local code 6 denotes its failure, not a
Wire return value. Failed setup is retried on later opportunities. An address-only
probe uses endTransmission(true); no ACK means no library initialization.
begin(..., false, false) leaves Wire configuration with firmware.

Checks and retries are spaced 5000 ms from completion using a fresh uint32 clock.
No tight-loop init, healthy-state reinit or catch-up burst. Drawing is suppressed
while unavailable. Recovery can initialize and redraw the latest stored state.
Application diagnostics occur on first result, state changes or changed probe code;
dependency diagnostics can still repeat. Existing address, geometry and layout stay.

Periodic health service follows monitoring/modem/logging. Normal sample rendering
still occurs before that sample's logging call. Setup has no application-level OLED
abort. Continued reachability depends on synchronous hardware calls returning.

### Regression and coverage

[test_oled_availability.cpp](../../test/test_oled_availability.cpp): startup checks
ACK/NACK/bus-code/init failure; retryBoundaries checks before/exact/after expiry,
no catch-up and no repeated notification; transitions checks fault/recovery and
healthy no-reinit; clockAndRollover checks wrap and post-completion anchors.
These directly exercise the production shared policy with synthetic callbacks.
monitoringContinues uses real shared classification/policy/logging with a modeled
caller; its modem counter is not UART servicing. No Wire/SSD1306/setup/loop executes.

### Revision and evidence

- Feature: `e591ef2de9cdb81d12048f52c0b8d3076b509bd8`.
- Merge: `08b8f3401af54d44561a8b4581ed8ab00ebd8f61`.
- Tree: `a1aa0b89246387d78cd98efe57557817f1de7083`.
- [B2 milestone](MILESTONES.md#vc-007b2): historical eight-suite push/PR execution
  PASS; local launch BLOCKED phase retained; historical reported build PASS.
- Physical OLED validation: **NOT PERFORMED**. No verified RED-to-GREEN claim.

Limits: another device can ACK; ACK/init do not prove rendering. Writes may fail
while ACK continues. Removal/replacement between checks may be missed. A 50 ms
transfer timeout does not bound full init/frame/service/loop; multiple calls and
unbounded internal locks remain. No measured responsiveness, guaranteed watchdog
safety or guaranteed physical reconnection recovery is established.

Reintroduction triggers: blind init, calling Ready rendering proof, pre-attempt
retry anchor, per-loop probes/init, healthy reinit, duplicate diagnostics, or
dropping latest-state preservation. Related: DEC-OLED-001.
Last reviewed: 2026-12-08 at `08b8f3401af54d44561a8b4581ed8ab00ebd8f61`.
Supersedes/superseded by: none.
