# Engineering decision register

Record revision: 1. These S3 records await owner review. The underlying software
choices are integrated in the accepted baseline; that is distinct from a newly
approved record or an independently established original approval date.

## Convention

Record ID/title/status, context, evidenced alternatives, choice/reason,
consequences/protected constraints, approval evidence, related source/tests,
reconsideration conditions, last-reviewed revision and supersession. Do not invent
approval rationale or dates. Alternatives reconstructed now are labelled
retrospective, not a claim of a historical discussion. Preserve superseded records.

## DEC-SENSOR-001

Title: anchor conversion wait after request return and use a fresh readiness clock.
Status: implemented/integrated choice; retrospective record pending S3 acceptance.
Original decision date: not established.

Context: the pre-request loop clock counted discovery/request time toward the wait.
A new start combined with a stale readiness clock could underflow. Current shared
gate solves both with request and clock callbacks.

Choice: retain asynchronous acquisition; start the 750 ms interval after request
return, then use a live readiness clock with overlap and one-time consume guards.
Reason supported by implementation/test evidence: exclude request work from the
wait while preserving cooperative scheduling and an independently testable gate.
This explains the code; it is not a fabricated verbatim owner rationale.

Retrospective comparison: old early anchor is faulty; changing only that anchor
leaves the stale-clock hazard; blocking delay would disrupt cooperative servicing.
No claim all alternatives were formally presented historically.

Consequences: conservative software wait; hardware request success and accuracy
remain outside the gate. Ordinary rollover is supported, not multiple missed wraps.
Preserve sampling, classification, fault recovery and other subsystem policies.

Original authorization: [MILESTONES authority A-B1](MILESTONES.md#authority-and-acceptance).
It explicitly permits focused correction/tests/build and conditional local commit,
not original push/PR permission. Exact original approval date is not established.
Integration: PR8; current owner baseline recognition is separate from that fact.

Related: [REG-SENSOR-001](REGRESSIONS.md#reg-sensor-001), its linked production/tests
and [B1 evidence](MILESTONES.md#vc-007b1). Reconsider on changed sensor API, resolution,
clock model or schedule, with owner approval where consequential and fresh tests.
Last reviewed: 2026-12-08 at `08b8f3401af54d44561a8b4581ed8ab00ebd8f61`.
Supersedes/superseded by: none.

## DEC-OLED-001

Title: treat availability as address/init evidence, not rendering proof.
Status: implemented/integrated choice; retrospective record pending S3 acceptance.
Original decision date: not established.

Context: library initialization alone was used as detection, despite discarded
Wire transfer results. Existing public APIs support a configured-address probe.
Choice: keep hardware calls in main, add shared policy, distinguish bus/probe/init,
retry from completion at five-second spacing, suppress drawing on observed failure
and allow recovery initialization/redraw. Do not patch or rewrite the driver.

Reason supported by source and original scope: a narrow diagnostic improvement
preserves the current architecture without claiming an unsupported render check.
Retrospective alternatives: initialization-only detection lacks ACK evidence;
driver patch/rewrite broadens scope. Historical discussion of all alternatives
is not established.

Consequences: observable NACK/bus/init outcomes improve diagnostics; ACK can still
coexist with blank output. Timeout is not a full-call bound; severe faults need
hardware validation. Preserve address, 128x32 geometry, pins, layout and monitoring.

Original authorization: [authority A-B2](MILESTONES.md#authority-and-acceptance);
input is the owner-supplied original B2 assignment in the authoring conversation,
not a tracked Git artifact or independently timestamped approval record.
Integration: PR9. S1/S2 approval and later baseline recognition do not replace the
original authority or prove physical correctness.

Related: [REG-OLED-001](REGRESSIONS.md#reg-oled-001), its linked source/tests and
[B2 evidence](MILESTONES.md#vc-007b2). Reconsider on confirmed hardware faults,
unacceptable measured latency, a reviewed library API change or needed physical
recovery strategy. Hardware/architecture changes need owner approval.
Last reviewed: 2026-12-08 at `08b8f3401af54d44561a8b4581ed8ab00ebd8f61`.
Supersedes/superseded by: none.

## Deferred record candidates

Classification/invalid readings, SMS ambiguity and bounded recovery, 30 s logging,
queue prioritization, CSV continuity/partial writes and provisional hardware are
candidate topics. Current source proves behavior, not missing original rationale.
Manual owner PR creation and Windows candidate verification are standing project
rules; do not fabricate historical approval dates when indexing them later.
