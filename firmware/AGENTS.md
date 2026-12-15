# Vaccine Carrier repository safeguards

We are building an ESP32 vaccine carrier monitoring prototype for university
coursework. It is not a certified medical device and is not for protecting real
vaccines or making clinical decisions. The owner makes final engineering
decisions. Codex performs approved work; ChatGPT may support planning and review.

## Ordinary conversation and optional methodology

These standing safeguards apply without activating a skill. Ordinary explanations
and read-only questions do not require a milestone plan, progress ledger,
engineering execution or vc-engineering activation. Do not create those artifacts
merely to answer a question. The optional vc-engineering methodology requires an
explicit owner invocation for the relevant assignment; it grants no permissions.

## Before authorized engineering changes

Read the actual owner authorization and [engineering index](docs/engineering/INDEX.md).
Verify repository, branch, baseline and existing work. Retrieve relevant
regressions/decisions, then inspect current source and tests. Load supporting
documents only as needed. Report conflicts or missing evidence before relying
on them. Historical passes apply to their identified revisions, not future edits.

## Preserve engineering constraints

Do not invent hardware capabilities, GPIOs or physical validation. Board, wiring
and power assumptions remain provisional. Hardware/GPIO/power and significant
architecture changes require owner decisions. Preserve sensor conversion timing,
classification, alerts, SMS ambiguity protections, logging/CSV contracts and OLED
evidence limits. Address ACK does not prove rendering. The tested CSV adapter is
distinct from production UnavailableSink. Never expose or commit credentials or
real contact details; preserve unrelated files and existing work.

## Bounded autonomy and Git

GREEN: continue routine inspection, implementation, tests, debugging, review and
record updates already covered by an approved plan without repeated approval.
AMBER: branches, worktrees, commits, pushes, CI/dependency/tool changes, network
verification and delegation need explicit milestone authorization. Honor an
existing grant under its conditions. RED: escalate material scope, hardware,
architecture, credentials, security/permission changes, destructive operations,
physical work and deployment. A tool denial needs normal escalation or BLOCKED;
never bypass enforcement. Review feedback does not expand scope.

Use the authorized feature branch. Preserve history and unrelated changes.
Stage, commit or push only when explicitly allowed. The owner manually creates
PRs; prepare TVoice title/body/URL when requested. Merge, synchronization and
branch/worktree deletion need specific authorization. A comparison URL for an
uncommitted/unpushed branch is prospective and unavailable until authorized push.
Use inline execution initially; do not delegate without authorization.

## Verification, recovery and handoff

Use [current workflow commands](.github/workflows/host-tests.yml) and the existing
[PlatformIO environment](platformio.ini) only when the assignment requires and
permits execution. Separate compilation, executable execution, remote CI, source
inspection and physical validation. Record exact revisions and limitations.
On Windows launch blocks, stop repeated known-blocked attempts; preserve security
and report BLOCKED. A candidate commit/push needs explicit authorization and is
not owner acceptance. Claim RED-to-GREEN only after observing both executions.

Review every new untracked file directly for content, links, UTF-8 and whitespace;
git diff/check does not cover it. Verify a resumed ledger against authorization,
plan and actual Git/files before continuing. Keep unresolved findings and useful
decisions in authorized records. Disclose self-review versus independent review,
report criteria/evidence/limits, and stop at the approved handoff.
