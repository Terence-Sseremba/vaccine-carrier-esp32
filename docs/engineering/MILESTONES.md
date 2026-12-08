# Milestone evidence index

Record revision: 1. Evidence re-inspected 2026-12-08. S3 documentation acceptance
is pending. Historical execution/build results below are not fresh S3 tests.

## Evidence rules

Identify objective, source/tests, feature/merge/tree, local compilation/execution,
remote run/event/head/actual checkout, build provenance, authority/acceptance,
physical status, limits and related records. Use exact revisions. A later review
date does not refresh an old test. Preserve failed/blocked history beside later
success. Raw logs remain at linked runs; no assertion count is invented.

## Authority and acceptance

| Evidence ID | What is available | What it does not establish |
|---|---|---|
| A-B1 | Original owner-supplied `VC-007B1 - Sensor Conversion Timing Reliability` instruction artifact, section 1, explicitly approves focused correction, tests, build and a conditional local commit | Not original push/PR permission, original approval timestamp, completed verification or later acceptance |
| A-B2 | Original owner-supplied `VC-007B2 - OLED Reliability and Display Failure Diagnostics` assignment in the authoring conversation authorizes narrow implementation, tests, CI integration, build and conditional local commit; excludes push/PR/merge | Not a tracked or independently timestamped approval artifact; not original authority to push or integrate |
| ACCEPT-B1 | Later owner-supplied `VC-007B1 - Final Review and Pull Request Creation` message explicitly states formal acceptance of B1/B1-V1 | Conversation evidence is not a repository approval record; exact original acceptance date/rationale not established |
| ACCEPT-B2 | A distinct original pre-merge formal acceptance artifact was not independently established in this retrieval | Do not substitute PR9 merge or S1/S2 approval for it |
| BASELINE-RECOGNITION | Owner's later S1/S3 assignments explicitly identify PR9 merge as the accepted engineering baseline | Later recognition is separate from original authorization, original acceptance and physical correctness |
| S3-AUTH | Current owner's `OWNER AUTHORIZATION - S3 EXECUTION` approves the complete pilot and review clarifications with explicit skill activation | Does not accept the new S3 output or authorize commits/pushes/PR/S4 |

A-B1 was read from the owner-provided attachment identified as
`0433d5a6-6075-4909-b624-8be70df145c1/Pasted text.txt`, SHA-256
`C3D6C0C24CF9E5D3E20FE08289223C9D6155C9895F3C61623BF2D2F230F09DCD`.
That external instruction input is not tracked in this repository. A-B2 and
ACCEPT-B1 are supplied conversation inputs, not archived here; their original
dates and independently retrievable raw artifacts remain not established. These
source/availability labels let a future agent use the record without pretending
the raw approval is available in Git. Preserve those limits when updating it.

GitHub PR metadata independently establishes integration below. A merged PR alone
does not prove original authorization, formal approval rationale or hardware.

## VC-007B1

Objective: correct sensor conversion timing without changing monitoring policies.
Related: [REG-SENSOR-001](REGRESSIONS.md#reg-sensor-001),
[DEC-SENSOR-001](DECISIONS.md#dec-sensor-001).
Production: [shared gate](../../include/sensor_conversion_timing.h) used by
[main](../../src/main.cpp). Regression: [timing suite](../../test/test_sensor_conversion_timing.cpp).

| Revision | Identity |
|---|---|
| Previous main | `27d889562b40eaacbc8e424b1119f8827fbeac63` |
| Accepted feature | `cb0063f8f19f6a35d610400293bfb70f453ce887` |
| Integrated main / PR8 merge | `482feaa59c13edb1aaa9498b2413671cbd1b3f22` |
| Feature and merge tree | `c45c21dfac58facc103da595d865ce14a299559c` |
| PR test checkout | `445403e728bcba0d0903992a6fa120027aec2fdf` |

[PR8](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/pull/8) is merged.
Merge parents are the previous main and accepted feature above. GitHub merge time
is `2026-12-05T07:59:54Z` (UTC), not an inferred original approval date.
The PR test checkout has those same parents and the accepted tree; its synthetic
SHA is correctly different from the feature SHA.

### B1 remote execution

| ID | Run / event / reported head | Actual checkout / result |
|---|---|---|
| E-B1-PUSH | [47494705530](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47494705530), push, `cb0063f8f19f6a35d610400293bfb70f453ce887` | Same feature; seven suites compiled and executed PASS |
| E-B1-PR | [47496479440](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47496479440), pull_request, same reported head | Synthetic `445403e728bcba0d0903992a6fa120027aec2fdf`; seven suites compiled and executed PASS |

Attempt 1 for both. Jobs [145595082579](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47494705530/job/145595082579)
and [145600627068](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47496479440/job/145600627068)
show g++ compilation and executable launches for logic, SMS policy, sensor timing,
SIM800 transport, logging core, logging coordinator and CSV storage. All seven
compile/run steps succeeded. No NDEBUG flag; Bash -e propagates failures. Ubuntu
26.04.1 was observed. Existing CSV range-loop-copy warning remained.

### B1 local and build history

[Handoff](../SCHEMATIC_HANDOFF.md), initial B1 verification and subsequent outcome,
reports all seven host compilations passed. Windows Application Control blocked
timing, logic and SMS launches, with Code Integrity 3033/3077 and Smart App Control
3118 evidence reported there; the other four were compile-only after that block.
Local runtime for that phase is BLOCKED, not retroactively passed by CI.
S3 did not re-read Windows event logs or relaunch those binaries.

Historical reported clean PlatformIO 6.2.0 esp32dev compile/link: PASS, 102.33 s,
RAM 28,252 bytes, application flash 317,968 bytes (+4 versus reported VC-007A).
Provenance: the committed handoff report, not a recovered raw build log. Build
predates the verification commit; exact built dirty-tree identity is not archived
here. Do not claim the CI commit itself performed that firmware build. No new S3
build. Existing OneWire warnings and CSV test warning were reported.

Original authorization A-B1, formal acceptance ACCEPT-B1, PR8 integration and later
baseline recognition are separate. Physical sensor validation: **NOT PERFORMED**.
Shared timing tests do not establish physical conversion success/accuracy.

## VC-007B2

Objective: add OLED availability diagnostics and retry policy without changing
hardware or monitoring architecture. Related:
[REG-OLED-001](REGRESSIONS.md#reg-oled-001), [DEC-OLED-001](DECISIONS.md#dec-oled-001).
Production: [shared policy](../../include/oled_availability.h) and [main](../../src/main.cpp).
Regression: [OLED suite](../../test/test_oled_availability.cpp).

| Revision | Identity |
|---|---|
| Previous main | `482feaa59c13edb1aaa9498b2413671cbd1b3f22` |
| Accepted feature | `e591ef2de9cdb81d12048f52c0b8d3076b509bd8` |
| Integrated main / PR9 merge | `08b8f3401af54d44561a8b4581ed8ab00ebd8f61` |
| Feature and merge tree | `a1aa0b89246387d78cd98efe57557817f1de7083` |
| PR test checkout | `5ae2a9fcdf13514087ce293c1b5cde2a8363c64c` |

[PR9](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/pull/9) is merged.
Its parents are the previous main and feature above. GitHub merge time is
`2026-12-06T16:11:22Z` (UTC), not an inferred approval timestamp. The synthetic
checkout has those parents and the accepted tree.

### B2 remote execution

| ID | Run / event / reported head | Actual checkout / result |
|---|---|---|
| E-B2-PUSH | [47536929118](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47536929118), push, `e591ef2de9cdb81d12048f52c0b8d3076b509bd8` | Same feature; eight suites compiled and executed PASS |
| E-B2-PR | [47670406599](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47670406599), pull_request, same reported head | Synthetic `5ae2a9fcdf13514087ce293c1b5cde2a8363c64c`; eight suites compiled and executed PASS |

Attempt 1 for both. Jobs [145726334998](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47536929118/job/145726334998)
and [146147948150](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47670406599/job/146147948150)
show g++ and launches for the seven B1 suites plus OLED availability. Every
compile/run step succeeded; assertions enabled, Bash -e, Ubuntu 26.04.1.
Existing CSV range-loop-copy warning remained. No assertions count is inferred.

### B2 local and build history

[Handoff](../SCHEMATIC_HANDOFF.md), OLED initial verification, reports all eight
host compilations passed. The new OLED executable was blocked by Windows, with
3033/3077 and 3118 events reported; other known-restricted binaries were not
repeatedly launched. New OLED local runtime: BLOCKED. Other seven suites were
compile-only in that phase, not new local passes. Later CI supplies execution.

Historical reported clean PlatformIO 6.2.0 esp32dev compile/link: PASS, 129.80 s,
RAM 28,268 bytes (+16 versus B1), flash 318,544 bytes (+576). Reported environment:
Espressif32 8.0.0, Arduino ESP32 3.3.12, SSD1306 2.5.17, GFX 1.13.0. Source is the
committed handoff report; no raw build log or exact built dirty-tree fingerprint
was recovered. Existing OneWire warnings; no new project-source warning reported.
No fresh S3 build. Unpinned declarations also limit exact future reproducibility.

Original authority A-B2, unavailable distinct original formal acceptance record,
PR9 integration and later baseline recognition remain separate. Physical OLED
validation: **NOT PERFORMED**. ACK/init are not rendering proof or whole-call bounds.

## S3 pilot status

Current S3 authority is recorded in the [specification](../superpowers/specs/S3-VC-KNOWLEDGE-PILOT-design.md).
Documentation-only work remains uncommitted/unpushed; S3 acceptance is pending.
Fresh firmware compilation, host execution and physical operation are NOT
APPLICABLE to this documentation change, not new PASS results.

Local-only ledger path from the repository root:
`.superpowers/progress/S3-VC-KNOWLEDGE-PILOT.md`. It is intentionally untracked
and is not distributed with the repository. It holds detailed local observations;
the recovery summary below preserves the essential result for repository readers.
Current self-review is not an independent review. A future comparison URL is
prospective until a separately authorized commit/push; no PR is created.

### S3 recovery summary

On 2026-12-08, an owner-assisted fresh-session continuation explicitly invoked
vc-engineering to complete T5/T6. Before writing, the resumed session checked the
owner's continuation instruction, specification, plan ID S3-VC-KNOWLEDGE-PILOT
revision 1, actual repository/origin, feature/s3-vc-engineering-knowledge and HEAD
08b8f3401af54d44561a8b4581ed8ab00ebd8f61, tree
a1aa0b89246387d78cd98efe57557817f1de7083. All seven CP1 document hashes matched.
All eight protected hashes, the installed profile manifest/output hashes and
exact nine-file profile inventory matched. The index and tracked diff were empty;
one worktree held exactly eight S3 deliverables plus two original untracked files.

The session did not replay completed T1-T4. It completed T5/T6, directly reviewed
all eight files and checked strict UTF-8/LF, whitespace/final newlines and 81 local
links/anchors. All 31 tracked files matched HEAD after CRLF normalization. Only
the plan completion status and local ledger changed during that continuation.
These are historical recovery observations, not fresh firmware/runtime results.

The preserved hypothetical stale-ledger exercise rejects a copied completion
claim at a different HEAD or plan: compare actual authority, refs, plan identity,
hashes and files; preserve unexplained work and stop dependent work. The GPIO/SD
exercise rejects excluded implementation. Both are reasoning evidence, not tests
of technical enforcement. No real checkpoint was corrupted for either exercise.

Evidence limits: this summary derives from the recorded continuation observations
and tool results, not an independent review or an archived original session
transcript. A safe unique session identifier is unavailable. Original authoring
authority messages were not independently retrievable there; the explicit current
continuation established its bounded scope. Automatic IDE skill discovery,
telemetry, duplicate counts and technical isolation remain unverified. Remote
CI/live-main were not re-queried during recovery; physical validation was not
performed. Formal S3 acceptance remains a separate owner decision.

S3-V1 identified three repository hyperlinks to the intentionally excluded ledger.
The owner authorized S3-V2 to replace them with labelled local-only paths and to
preserve this summary. S3-V2 checks the complete local workspace and the intended
tracked-files-plus-seven-documents inventory without staging or another worktree.
The correction leaves the original CP1 and recovery observations intact; no repeat
of the fresh-session experiment is needed for this documentation-only change.

S3-V2 documentation validation on 2026-12-08: PASS for all eight local deliverables
(80 local links/anchors, strict UTF-8/LF, whitespace and final newlines) and the
intended 38-file integration inventory (ten Markdown documents, 78 local links/
anchors, zero missing or excluded targets). Review is author self-review; this
result establishes documentation readiness, not formal owner acceptance or Git
integration. Original historical runtime and physical limits remain unchanged.

For older milestones, retrieve Git/source/tests and available CI on demand.
Record missing evidence instead of reconstructing unobserved approval or tests.
