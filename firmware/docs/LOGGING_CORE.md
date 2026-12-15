# VC-006B logging core

`include/logging_core.h` is header-only C++17 with no Arduino or hardware dependencies.
VC-006C1 connects it to firmware through `logging_coordinator.h` using an explicit
unavailable-storage placeholder. No physical storage is connected. Monitoring
remains at its existing 2-second cadence.

Create one `logging::Factory` per boot with a caller-owned boot identifier value.
The factory copies it into fixed storage (1–39 bytes plus NUL). Each successful
record creation assigns a shared 64-bit sequence starting at 1. Invalid arguments
return false, leave the output unchanged and consume no sequence. Sequence
exhaustion returns false rather than wrapping. Boot ID uniqueness is the caller's
responsibility. A reset creates a new sequence domain; no state persists here.

Pass completed samples with their existing classification to `temperature()`.
This core does not classify temperature or decide events. Nonfinite readings,
explicitly invalid samples, and SensorError status produce invalid records with
empty CSV temperature. Values such as the DS18B20 sentinel 85 C must already be
marked invalid by the caller's existing classifier. `event()` accepts all specified
logging categories and details up to 127 bytes; oversized text is rejected, never
truncated. SMS_SUBMITTED denotes modem acceptance, not recipient delivery.

`Schedule::due(now)` returns true on the first completed sample and subsequently
at the configured interval (default 30 seconds). Zero means every call. Delayed
calls produce one record, not catch-up bursts. Unsigned subtraction explicitly
handles ordinary uptime rollover provided actual elapsed time since the last
call that returned true (the scheduling anchor) remains below 2^32 milliseconds.
The interval between consecutive calls alone does not guarantee this bound.
After a full elapsed wrap the 32-bit clock cannot distinguish elapsed durations;
call frequently enough to evaluate a due sample before that bound is reached.
Raw 32-bit uptime is preserved in CSV; sequence orders rows across rollover.
No calendar time or RTC is provided.

CSV headers are `TEMPERATURE_HEADER` and `EVENT_HEADER`. `formatCsv()` returns
Ok, BufferTooSmall, or InvalidRecord, and reports required bytes including NUL
for a valid record. Failure clears nonempty output buffers. Text fields are always
quoted; quotes are doubled, embedded CR/LF preserved, rows end CRLF. Temperature
uses two decimals and rounding half away from zero, with a literal decimal point.
Formatting rejects valid temperatures beyond +/-1,000,000 C. Output is bounded;
512 bytes suffices for every supported row. Do not mutate public Record arrays
without preserving NUL termination and field invariants. CSV quoting does not
sanitize spreadsheet formulas in caller text.

`Queue<N>` allocates N records inline and never waits for storage. All event
records and invalid sensor samples are important. When full, evict the oldest
routine sample and append the new record. If all queued records are important,
reject the incoming record, even if important. Survivors retain creation order.
Every rejection or eviction increments `dropped()`, so sequence gaps are expected.
An incoming reference may alias a queued record. The eviction path snapshots that
record before shifting entries, using one fixed-size temporary and no allocation.
Callers must inspect push results and counters and report loss locally; the core
does not recursively generate LOG_RECORD_LOSS events into an already full queue.
No queue can guarantee retention under unlimited load. Counters are uint64_t and
can wrap after 2^64 increments. Neither factory nor queue is thread safe.

Implement `Sink::write(const Record&)` for a future storage adapter. It returns
Unavailable, Failed, Accepted, or InProgress. `Queue::service()` makes at most one attempt;
only Accepted removes the head. Failed/Unavailable/InProgress retain it.
InProgress leaves health and failure/recovery counters unchanged. Empty service makes
no sink call and returns Unavailable without changing health. Health transitions,
failure count and recovery count are queryable; first success after Failed or
Unavailable increments recoveries. Caller controls retries/backoff and observes
health changes to emit STORAGE_FAILURE/RECOVERED; no automatic retry loop exists.
Accepted means adapter acceptance, not durable persistence. Partial/ambiguous
writes require adapter policy using boot ID/sequence to recognize duplicates.
Sink calls themselves may block: this interface does not make SD nonblocking.

VC-006C still requires approval of actual module/voltages, SPI pins, queue size,
flush and retry cadence, boot ID generation, duplicate/partial-row recovery, and
storage-health presentation. RAM records are lost on restart. No physical storage
or hardware behavior is validated by these tests.

## VC-006C1 coordinator

`Coordinator<Capacity>` defaults to 16 inline records; this is a bounded prototype
buffer, not journey retention. `begin(bootId, now)` copies the caller's identity,
enqueues BOOT once and rejects a second initialization. One factory owns the shared
sequence. `sample()` accepts a completed reading, the existing TempState,
AlertDecision and SmsEvent by const reference/value. It never calls classification
or alert/SMS policy. The first completed sample is logged immediately, followed by
one routine row on completed samples at least 30 seconds after the last due anchor.
It does not run, postpone or reschedule sensor conversions.

Ordering within sample handling is: state events, routine row if due, existing
alarm reminder, existing SMS policy event. Initial NORMAL emits no recovery;
initial LOW/HIGH/fault emits the corresponding event. Fault-to-LOW/HIGH emits
SENSOR_RECOVERED followed by LOW/HIGH, without an intermediate NORMAL. Fault-to-NORMAL
emits SENSOR_RECOVERED followed by TEMPERATURE_RECOVERED. Repeated state produces
no transition events; reminders are recorded only when supplied by existing policy.
Invalid values retain caller-provided sensor-fault meaning and empty CSV temperature.

`observeSms()` compares read-only latest transport snapshots. Attempt and queue
loss details contain aggregate totals/latest identifiers, not one row per historical
attempt/loss. SUBMITTED means modem ACK only. REJECTED, AMBIGUOUS, DEFERRED and EXPIRED
are represented as SMS_FAILED with the precise observed outcome in details; this
category does not assert a definitive delivery failure for ambiguous outcomes.
Intermediate outcomes overwritten between observations are unobservable, and an
unchanged snapshot generates no repeated record. No raw UART text, recipient or
SIM credentials are logged. No transport refactor or new policy is introduced.
Outcome records are triggered by changes in observed event ID or outcome, never
by a CMS-only change. The transport's global last-CMS diagnostic can change during
unrelated commands, so it is intentionally omitted from per-SMS outcome details.
Snapshot reads retain it as unassociated diagnostic information. Attempt counters
remain independently observed; nonterminal snapshots update the comparison state,
allowing a subsequent observed retry outcome for the same event to be recorded.

`service(sink, now)` validates CSV using VC-006B formatting, then attempts at most
one queued record per 1000 ms opportunity, with unsigned elapsed-time scheduling.
No catch-up loop exists. Failed/unavailable records remain at the head, subject to
the existing overflow policy. Formatting failures retain the head and increment
formatFailures; they can prevent draining until the caller resolves the cause.
The fixed 512-byte CSV workspace belongs to the coordinator. The Sink still accepts
Record, so a future physical adapter remains responsible for CSV output and durability.
One STORAGE_FAILURE/RECOVERED event is attempted per observed health edge; failed
enqueues are counted. Loss reporting uses counters rather than recursive loss events.
Queue occupancy, total queue losses, rejected enqueues/construction, formatting
failures, accepted/failed/unavailable attempts and latest storage health are exposed.
Empty service makes no storage observation and never changes health. UNKNOWN means
no attempt observed; ACCEPTING means acceptance observed, not card durability.

Firmware uses UnavailableSink: no added SD/SPI dependency, driver, pins, file creation or
physical writes. It will eventually fill its queue and visibly count record loss.
Diagnostics are appended as one LOG line at the existing 10-second Serial status
cadence using bounded snprintf and a 384-byte stack buffer, followed by Serial.write.
This avoids Print::printf's long-line heap allocation; output may still wait for
UART capacity as before. OLED layout is unchanged. The sink's execution time is not bounded by the
interface. A future slow sink can delay the cooperative loop despite one-call
throttling. Fake storage does not validate SD timing, power or watchdog safety.

At setup, two calls to the existing ESP32 esp_random() API supply a best-effort
boot label. This adds no credentials, persistent counter, wireless activation or
new peripheral assumptions. SDK RNG entropy prerequisites are not established
here: labels may collide and persistent uniqueness is not guaranteed. The RNG
may briefly busy-wait at setup; it is not invoked in the monitoring loop. No clock
synchronization or calendar timestamps are added.

Host fake-time tests exercise completed samples at 2-second intervals, not actual
DS18B20 conversions. Physical scheduling, UART timing, power and storage integration
require later approved hardware validation. The coordinator and sink must be used
from one execution context, with no reentrant calls; accepted sinks must copy any
record they retain after returning. Queue/boot/retry/flush decisions for physical
storage remain subject to later approval.

## VC-006C2A software CSV storage adapter

`include/file_storage.h` defines one active file with open/create, close, size,
bounded read, counted append, flush, and truncate operations. It has no Arduino,
ESP32, SPI, or SD dependency. `include/csv_storage_sink.h` implements the existing
`Sink` contract using an injected `FileStorage`. Temperature records go to
`temperature.csv` with `TEMPERATURE_HEADER`; event records go to `events.csv` with
`EVENT_HEADER`. The formatter in `logging_core.h` remains the source of row bytes.
The memory fake in `test/fake_file_storage.h` injects operation failures and retains
exact file bytes across simulated adapter restarts. Production `src/main.cpp` still
uses `UnavailableSink`; there is no physical storage integration.

The adapter accepts a row only after a full counted append and successful flush,
or when a later scan finds the exact pending serialized row complete at the tail.
It reports Unavailable for backend inaccessibility and Failed for other I/O,
formatting, validation, repair, or scan-budget outcomes. Neither flush success nor
reconciliation proves physical power-loss durability. Boot ID collisions and
misleading backend reports can cause duplicate or missing records. RAM queue
contents are lost on restart. This adapter does not add another queue.

An existing file's header must match exactly. A new header is appended and flushed
before a row. Row scanning treats CRLF inside quoted fields as data and recognizes
doubled quotes. A valid final row without its optional CRLF is preserved; a CRLF
separator is appended and flushed before the next row. If that row is the pending
record's exact content except for CRLF, adding and flushing CRLF completes it
without a duplicate append. An invalid interior row,
mismatched or partial header, or unknown tail fails closed. Automatic truncation is
currently disabled: this adapter has no durable evidence establishing ownership
of an interrupted append and its offset. A matching prefix, even a long one, does
not establish ownership. Short writes therefore require operator recovery when
they leave incomplete CSV. Restarted adapters preserve unknown tails. A separator
write accepting only CR also fails closed with AmbiguousTail on retry; it is never
truncated. The truncate backend operation is reserved for a future approved
ownership mechanism, and the repair counter remains zero.

A successful FileStorage open must hold an exclusive content lease until close,
covering other writers and media replacement. generation() returns a token that
never repeats after content modification, append, truncation, rollback or file/media
replacement, including same-size changes, across reopen calls. Token exhaustion or
inability to establish continuity must fail closed. The adapter compares tokens
before using cached scans, after each read and before reconciliation or append.
Verified successful appends advance the cached generation and size.
Uncertain mutations invalidate the cache. A generation comparison alone is not
atomicity: the exclusive lease must prevent changes between that comparison and
append/flush. A future physical backend must actually enforce these guarantees;
filesystem size or timestamp alone is insufficient. The fake's setFile method is
the replacement/modification API; direct mutation of its inspection maps is outside
the fake contract. Fault tests deliberately violate the lease to check detection
at the explicit validation boundaries.

The configurable scan budget limits bytes read during one `write()` call, including
incremental validation of an existing file. On budget exhaustion the sink returns
InProgress with a Budget diagnostic and retains scan progress for the next service
opportunity. The coordinator still offers at most one attempt per 1000 ms; normal scanning emits no failure or recovery edge. A genuine failure remains
recorded through progress; only acceptance establishes recovery. No immediate retry loop occurs. The budget does not limit time spent
inside a backend operation, so physical backend timing needs separate validation.
The optional injected `StorageClock` reports observed call latency in microseconds;
host measurements do not establish firmware timing bounds.

Diagnostics expose last destination, operation and error, short-write count,
repair count (currently zero), acceptance-after-failure count, and last measured
latency. The coordinator's existing queue loss and health counters remain the
authoritative logging-level view. Fault-injection tests cover exact CSV bytes,
retries, disconnection, partial writes, ambiguous flushes, fail-closed tails, malformed
content, budgeted scans, and queue interaction. No physical SD, power-loss, or
watchdog behavior is validated here.

Unread uint64_t lengths are capped to the fixed chunk and remaining byte budget
before size_t conversion. A zero or short read exits with failure; every successful
scan iteration consumes positive bytes. No multi-gigabyte allocation is needed for
the synthetic 4 GiB boundary regression.

## VC-006C2B-H1 storage contract and throughput hardening

WriteResult appends InProgress without renumbering the previous outcomes. A sink
call returning it still counts as a coordinator service invocation and consumes
the existing 1000 ms opportunity. It never acknowledges the head, changes health,
or increments failure or recovery counters. The adapter's genuine-failure latch
also survives progress. No new Health state or immediate retry loop is introduced.

Each destination keeps independent parser progress and validated token/size/tail.
Reopen requires an exclusive lease and matching token AND exact size before reuse.
Successful exact appends and flushes obtain a post-write token and verify the exact
expected size before advancing cached state. Overflow is checked before mutation.
This relies on the backend lease excluding unrelated changes throughout the
operation; adopting a post-write token alone is not a concurrency guarantee.
Short writes, failed flushes, token errors and lease loss invalidate trusted state.
Reconstruction begins untrusted. Ambiguous full rows can be reconciled only after
conservative validation; incomplete rows and headers remain unchanged and blocked.
The recoveryRequired() query classifies the last header mismatch, invalid CSV or
ambiguous tail as requiring operator recovery. It does not clear queue failure
health. No automatic truncation, rotation, overwrite or quarantine is performed.

Scan state stores bytes, never a borrowed Record pointer. If overflow evicts a
routine head during scanning, the next service formats the actual current head.
Queue admission, ordering, priority and capacity remain unchanged.

The deterministic fake now owns private content and per-file continuity tokens.
A checked allocator never wraps or reuses tokens; exhaustion prevents mutation.
Supported external replacement is rejected while leased, competing open fails,
and all file operations require an active lease. Denied adapter opens do not close
another caller's lease. Explicit loseLease, exhaustTokens and violateLease hooks
are fault injection, distinct from normal backend operations. Changes to one file
do not invalidate the other's token. Flush rollback changes the affected token.
This models a single-threaded lease; it is not a physical backend or a thread-safe
filesystem. Physical removal and remount continuity must be established separately.

Host regressions distinguish cold validation from steady append throughput,
including continued sample/event production, queue-head eviction, genuine failure
followed by progress, same-size replacement, ambiguous flush, partial writes,
lease denial/loss, exhaustion, reconstruction, 4 GiB lengths and zero-byte reads.
Test loops use explicit limits. Finite queue retention during arbitrarily long
startup validation is not guaranteed. Production still uses UnavailableSink.
No physical SD compatibility, power-loss durability, exactly-once persistence,
RAM queue persistence over reset, safe removal, or real-time latency is established
by these software tests. Backend operation latency remains unbounded by byte budgets.

## H1-R2 corrections and validation status

The CSV parser now rejects a delimiter after the schema's final expected field:
it introduces an extra column even when the added field is empty. Tests written
for both destinations cover trailing delimiters, extra nonempty columns, malformed
interior/final rows, optional terminators, unchanged bytes and no append. Valid
quoted commas, doubled quotes and multiline fields continue to use formatCsv().
These are implemented checks and test definitions, subject to runtime verification.

Backend Unavailable results are preserved at token checks and post-write token/size
verification. A successful backend call with a mismatched token or size remains
Failed/Continuity. Publication uses the existing FileResult internally; no public
result or file method was added. Every uncertain exit invalidates affected cached
validation. Tests written cover missing availability at initial/read/reconciliation
checks and after append, queue retention, conservative rescan and no duplicate append.
The steady-state tests use distinct records and compare complete destination bytes;
continued production asserts 41 accepted records, zero losses and exact output.
Same-destination eviction asserts one loss and only the surviving sample rows.

No H1 host suite currently has a verified runtime pass. Earlier H1 compilations
were reported successful, but Windows Smart App Control blocked executable launches;
the apparent coordinator pass was invalidated by matching enforcement evidence.
The PlatformIO launcher was blocked before H1 firmware compilation. The earlier
separate ESP32 adapter compilation was compile-only and did not link the adapter
into production. During H1-R2, the ordinary storage-test compilation attempt exited
with code 1 and no diagnostic output; no successful R2 compilation or execution is
claimed. Known-blocked executables and PlatformIO were not relaunched. All R2 test
outcomes remain unverified pending an authorized execution environment.

No physical SD backend is integrated. Host checks cannot establish physical media
reliability, power-loss durability or exactly-once storage. RAM queue records remain
volatile across reset. No hardware validation or firmware runtime timing evidence
is established by this correction pass.
