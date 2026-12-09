# VC-007D2 isolated FatFs FileStorage prototype

Status: isolated candidate for owner merge consideration, pending final owner
approval and repository synchronization. [PR #11](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/pull/11)
is not recorded as merged. The [V1 verification and fresh review](#v1-verification-and-fresh-review)
section supersedes the pre-V1 verification status preserved below. VC-007D2 is
not fully closed.

Historical implementation baseline: main
`90dabf9a5ed5cae03b704564ff30c1b53422092b`, tree
`6d8cbc5c344432ec076c7af80cb8be866d306386`. The original owner instruction
accepted D1 and authorized this isolated implementation, host verification, a
feature branch and a conditional local candidate commit. At that phase it
prohibited remote operations, physical mounting, GPIO assignments and production
storage integration. Later verification evidence is recorded in the V1 section.

## Boundary and ownership

[FatFsFileStorage](../include/fatfs_file_storage.h) implements the unchanged
[FileStorage contract](../include/file_storage.h), through injected FatFsIo calls.
[Portable implementation](../src/fatfs_file_storage.cpp) has no Arduino dependency.
[DirectFatFsIo](../include/fatfs_native_io.h) and its
[binding](../src/fatfs_native_io.cpp) translate to f_open/f_size/f_lseek/f_read/
f_write/f_sync/f_close only when ARDUINO_ARCH_ESP32 is defined. There is no mount,
format, unmount, raw-sector or GPIO operation. Nothing instantiates this binding
in production; [main](../src/main.cpp) still uses logging::UnavailableSink.

One FatFsIo boundary belongs to exactly one FatFsSession for its lifetime. The
session outlives all its FileStorage wrappers, owns two per-destination tokens,
and permits one logical file lease across those wrappers. A competing open makes
no native call and cannot close the valid owner's handle. FileStorage close is
idempotent. All objects are noncopyable, single-context and non-reentrant, not
thread-safe. They contain no additional logging queue or dynamic allocation.

For the future native binding, one unique FatFsVolume object must represent the
actual exclusively owned mounted volume. It permits one DirectFatFsIo binding
and is retired when that binding is destroyed. Its future owner must prohibit
all bypass writers, raw writes and unnotified lifecycle changes. Its incarnation
callback must report known unavailability/remount. No such physical mount owner
is implemented here. Object guards enforce application ownership within this
model; they cannot stop physical removal or arbitrary code bypassing the owner.
If that exclusive environment cannot be established, do not use this backend.

Only temperature.csv and events.csv are accepted. Native opening first requests
an existing file. Only a specific NotFound permits create-new; all other errors
fail and poison. Create-new must fail if the file already exists. No truncating
open mode, guessed mount prefix, path traversal or repair is permitted.

## Synchronization and finalization gate

Logical ownership is independent of the native FIL lifetime. EVERY operation
that successfully opens a native handle observes its finalization before returning.
Open/create and append also synchronize before finalization; flush explicitly
opens, synchronizes, finalizes, then checks incarnation before returning Ok.
Read/size operations also observe finalization errors. A failed primary operation
still gets exactly one native close attempt. The first failure is retained.

Consequently no native handle, buffered append or error-returning close is left
for FileStorage::close(). That method only releases the logical lease and performs
no I/O. Header flush followed by read, later append, and post-flush generation/size
checks reopen under the SAME logical lease; a failure there still precedes CSV
acceptance. Generation itself checks the session incarnation. Readable exact-tail
reconciliation also passes through finalized read operations. The adapter and its
finish/acceptance logic are unchanged.

The native binding observes both f_sync and f_close results. It preserves f_read/
f_write progress even when FRESULT is not FR_OK. FR_NOT_READY, FR_NOT_ENABLED and
FR_INVALID_DRIVE map to Unavailable; FR_NO_FILE is special only for initial create.
Other native errors, including ambiguous disk errors, map to Failed. No native
failure is treated as successful persistence. A close failure retires the session; a
possibly invalid FIL is never retried/reused by that session. Native resources
whose close failed remain uncertain until the controlled restart boundary.

This resolves late error visibility at the software boundary, conditional on
correct native statuses and exclusive ownership. It does not establish card
durability or make a cached f_size result a media-presence proof. The installed
FatFs R0.15 declarations expose status-returning sync/close; its IDF implementation
is precompiled. Native target compilation/execution was not performed in the
pre-V1 phase; later reported build/link evidence and its limits appear in the
[V1 section](#v1-verification-and-fresh-review). Native runtime error handling
remains unverified.

## Generations, replacement and recovery

The session allocates checked monotonically increasing uint64_t values. Zero
denotes invalid, UINT64_MAX is reserved for compatibility with the CSV cache's
untrusted sentinel. Exhaustion fails BEFORE mutation and retires the session.
Initial observation/create and every nonempty append reserve destination-specific
tokens. An ordinary reopen, read, flush or empty append leaves the token stable.
Another destination's mutation does not change this destination's token.

beforeReplacement(path) reserves a new token BEFORE a controlled external change,
only when no logical lease exists. In the single-context model the caller must
perform that change before allowing another backend call. This models same-size
replacement between scan opportunities. It is not permission for live SD swapping
or a detector of unnotified writes. Raw mutation while leased is out of contract.
An incarnation change, explicit invalidate(), native failure, short transfer or
post-write size mismatch invalidates both tokens and permanently poisons the
session. A poisoned session returns its latched nonaccepting result without
further native operations. Even a new Session cannot reuse that retired FatFsIo.

Recovery reconstructs the native boundary, volume/session objects and CSV scan
caches together at a controlled restart; no reset/rearm method is supplied.
Tokens are unique during a session, including wrapper replacement and ordinary
reopen. Persistent global token uniqueness across power cycles is NOT claimed.
No old trusted cache may be paired with a restarted allocator. A persistent
incarnation mechanism is a later dependency for a stronger cross-reset guarantee.
The existing RAM queue remains volatile; the reconciliation test reintroduces a
record as fixture input and does not establish persistent production queue replay.

Malformed CSV/header/tails stay unchanged. They are adapter validation failures,
not native I/O failures, and do not authorize recovery mutation. truncate always
returns Failed with no I/O; the existing adapter never calls it. No formatting,
rotation, overwrite, quarantine or automatic truncation is implemented.

## Bounds and resource policy

FatFsLimits requires a caller-selected maxFileBytes; there is no production
default and no permanent 64 KiB policy. Zero or a value above the native offset
limit makes the wrapper unusable. Offset/length/null-buffer and remaining-size
checks happen before seek/write narrowing. Appends crossing the policy cap are
rejected before writing, without poisoning an otherwise healthy session. Existing
files exceeding the cap fail open rather than being rewritten. Short/zero native
transfers for a nonempty exact-range request poison; reported partial progress is
retained. An out-of-file request is rejected, not silently extended.

The configured native binding uses FSIZE_t/UINT numeric limits, not assumptions
that uint64_t offsets fit. Local D1 inspection found 32-bit FSIZE_t, no exFAT,
FatFs file-sharing lock disabled, per-file caching and a 10-second filesystem-lock
timeout. D2 changes no SDK options. Every operation now opens/closes a native
handle, adding latency and I/O overhead; no timing bound is claimed. Existing
512-byte CSV scan budgets, one-second service cadence, 16-record queue, priority
and loss policy remain. Large cold scans can overflow the queue. Future size caps,
latency and memory limits need measurements on the confirmed hardware.

## Tests and observed verification

[Native-I/O fake](../test/fake_fatfs_io.h) preserves bytes and injects operation
results/counts, incarnation changes and post-write size faults.
[D2 suite](../test/test_fatfs_file_storage.cpp) exercises the portable implementation
with the REAL existing CSV sink, coordinator and queue. It does not execute FatFs,
Wire, UART, Arduino setup/loop, an SD driver or a mount operation.

Seven assertion groups cover ownership/create/preservation/cleanup; bounds/caps/
tokens; zero/short/partial transfers with errors; operation failures; incarnation/
exhaustion/post-write checks; CSV/finalization/cold reconciliation/replacement;
and queue retention/InProgress/cadence/priority/loss. Finalization is faulted at
each of six native close points through complete CSV publication. Failure at any
point prevents acceptance. Incarnation is checked before and after operations;
physical removal without a reported error/change remains outside this evidence.

### Historical pre-V1 verification

The following records the original verification phase and its permissions at that
time. Later success does not turn these blocked or unperformed executions into
passes. See the superseding V1 section below for later evidence.

Local verification on 2026-12-08, repository root, feature branch
feature/vc-007d2-fatfs-backend, baseline above plus this implementation:

| Suite | Compilation | Execution |
|---|---|---|
| D2 backend (seven assertion groups) | PASS, exit 0, no diagnostics | PASS, exit 0, all seven groups printed PASS |
| Logic | PASS, exit 0 | BLOCKED by Windows Application Control; caught launch exception, wrapper exit 125 |
| SMS policy | PASS, exit 0 | NOT PERFORMED after confirmed launch block |
| Sensor conversion timing | PASS, exit 0 | NOT PERFORMED after confirmed launch block |
| OLED availability | PASS, exit 0 | NOT PERFORMED after confirmed launch block |
| SIM800 transport | PASS, exit 0 | NOT PERFORMED after confirmed launch block |
| Logging core | PASS, exit 0 | NOT PERFORMED after confirmed launch block |
| Logging coordinator | PASS, exit 0 | NOT PERFORMED after confirmed launch block |
| CSV storage sink | PASS, exit 0; existing range-loop-copy warning | NOT PERFORMED after confirmed launch block |

Compiler was existing C:/msys64/ucrt64/bin/g++.exe, GCC 16.2.0. Its directory was
prepended to PATH only inside each child PowerShell process, supplying compiler/
runtime DLL resolution; no persistent configuration changed. Initial compilation
without that directory exited 1 with no diagnostics; --version launched normally.
With the process-local tool path, compilation passed. Initial D2 execution reached
an assertion (exit -1073740791): its test incorrectly expected a warm CSV scan to
read again. The test now injects disappearance at the mandatory identity check;
the complete D2 suite subsequently executed successfully. This is correction of
a test assumption, not a claimed implementation RED-to-GREEN regression.

The D2 compile command was:

```text
g++ -std=c++17 -Wall -Wextra -pedantic -Iinclude -Itest src/fatfs_file_storage.cpp src/fatfs_native_io.cpp test/test_fatfs_file_storage.cpp -o <output>/test_fatfs_file_storage.exe
```

Actual output directory was the newly created TEMP subdirectory
vc007d2-fd3178f24851440daa100db99a86293c. Each executable was launched directly,
with launch exceptions treated as failures rather than retained zero exit codes.
Existing eight-suite compile inputs/flags came from the unchanged
[host workflow](../.github/workflows/host-tests.yml); output binaries were placed
in that same temporary directory. No outputs were added to the repository.

The logic launch reported: "An Application Control policy has blocked this file".
No blocked executable was retried; subsequent regression launches stopped.
No security control or execution identity was changed. Historical CI passes are
not substituted for current executions. Remote verification is NOT PERFORMED;
push/CI changes are not authorized. Native ESP32 compilation is NOT PERFORMED:
the guarded direct binding is excluded by the host preprocessor, and linking an
empty host translation unit does not validate that binding. Physical SD, durability,
power-loss, card identity, responsiveness and watchdog validation are NOT PERFORMED.

Review is author self-review, not independent review or formal owner acceptance.
The owner permits a local candidate despite documented Windows execution limits;
it remains a candidate. Next: owner review, then separately authorized completion
of regression execution and native compile/error propagation checks, followed by
hardware decisions and later physical validation. Production stays isolated.

## V1 verification and fresh review

This section supersedes the earlier verification status while preserving that
history. The previously verified candidate is
`4324795b027d7f7c52b90208407ca4e5f706ae26`, tree
`ee269afe08327642b0a6db5745c22a52a1aefbcc`, on
`feature/vc-007d2-fatfs-backend`, based on main
`90dabf9a5ed5cae03b704564ff30c1b53422092b`.

### Exact-candidate host CI

[GitHub Actions run 48115658509](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/48115658509),
[job 147652227542](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/48115658509/job/147652227542),
was a successful push run on 2026-12-08. The fresh Codex review inspected the run,
job conclusions and raw logs. Checkout explicitly reported the candidate SHA
above. All nine host suites compiled and executed successfully: logic, SMS policy,
sensor conversion timing, OLED availability, SIM800 transport, logging core,
logging coordinator, CSV storage sink and the isolated FatFs backend.

The logs show compiler commands and executable launches under Bash -e, with
assertions enabled. All seven FatFs assertion groups printed PASS. The existing
CSV range-loop-copy warning remained non-blocking. These are historical CI
executions inspected during the fresh review, not new test runs. The host build
excludes the guarded native binding and cannot establish native runtime behavior.

### Local native evidence and provenance limits

V1 historically reported a successful PlatformIO esp32dev compile/link using the
installed environment, and a separate relocatable link resolving the binding's
six external FatFs API symbols: f_open, f_lseek, f_read, f_write, f_sync and f_close.
These local results were not reproduced by the fresh review.

The fresh review inspected retained native objects, firmware ELF/binary/map and
the separate native_fatfs_link.o artifact. The map references the binding and
FatFs linkage. Raw local build logs and an exact-input manifest were unavailable
in the inspected evidence locations, so retained artifacts alone cannot establish
the complete build exit status or exact-input provenance. Fresh native symbol
inspection was unsuccessful: the inspection executable failed with a path/access
error. The six-symbol resolution therefore remains historical reported evidence,
not freshly verified symbol-table evidence. Compilation/linking does not verify
native runtime error handling. No builds or tests were rerun in the fresh review
or during this C1 documentation-only correction.

### Review outcome and outstanding work

The fresh Codex source review identified no blocking source defects and found
the isolated backend technically acceptable for owner merge consideration. This
was a fresh Codex review, not independent human review or final owner acceptance.
The unresolved local Codex configuration and ledger authentication concerns remain
separate from firmware source correctness. C1 does not investigate or resolve them.

Production still uses logging::UnavailableSink. No physical SD mounting or logging
is integrated, and no final hardware or GPIO decisions have been made. Exclusive
mounted-volume ownership and exclusion of bypass writers remain required. Live
hot-swapping is unsupported, and RAM queue contents do not survive restart.
Native runtime error handling, physical storage durability, power-loss behavior,
media removal detection, latency, runtime memory and watchdog behavior remain
unverified. This is an educational university prototype, not a certified medical
device; it is not for protecting real vaccines or making clinical decisions.

C1 changes only documentation in the working tree. PR #11 is not recorded as
merged, and VC-007D2 remains pending final owner approval and repository
synchronization. Any future committed candidate must be reviewed and its applicable
CI evidence confirmed before merge; the historical run above applies to its exact
candidate. Hardware integration and physical validation require a separately
approved milestone.
