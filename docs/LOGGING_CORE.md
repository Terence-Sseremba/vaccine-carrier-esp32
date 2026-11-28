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
Unavailable, Failed, or Accepted. `Queue::service()` makes at most one attempt;
only Accepted removes the head. Failed/Unavailable retain it. Empty service makes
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
