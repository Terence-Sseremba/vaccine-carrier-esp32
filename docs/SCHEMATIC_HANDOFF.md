# VC-005 hardware handoff — provisional development settings

This is an educational prototype, not a validated medical device. The original
teammate KiCad file is preserved locally at `.vc002-reference/test/IEEE work.kicad_sch`.
It contains four component symbols (ESP32-WROOM-32, DS18B20, SIM800L and an
ER-OLEDM0.91-1x-I2C OLED), but **no wires, nets, power circuit or pull-ups**.
The pin table below is a firmware proposal, not a verified schematic connection.

| Peripheral | Provisional ESP32 pin or setting | Verify before wiring |
| --- | --- | --- |
| DS18B20 DQ | GPIO4 | Probe lead colors; powered three-wire connection; approximately 4.7 kΩ DQ pull-up to 3.3 V |
| OLED SDA / SCL | GPIO21 / GPIO22 | Actual breakout pinout, 3.3 V supply, I2C pull-ups |
| OLED controller / size | SSD1306, 128×32 | Actual display model; the old firmware assumed 128×64 |
| OLED I2C address | 0x3C | Scan/verify on the actual breakout |
| SIM800L TXD → ESP32 RX | GPIO16 | Actual board pin availability and UART voltage matching |
| ESP32 TX → SIM800L RXD | GPIO17 | Level matching for the chosen modem breakout |
| Serial diagnostics | UART0 / USB interface | Actual development-board USB-to-UART arrangement |

The PlatformIO target remains `esp32dev` until the exact ESP32-WROOM-32
development board is identified. A bare WROOM-32 module needs its own power,
reset/boot and programming circuitry; it is not interchangeable with a complete
development board. Keep the modem on a separate hardware UART from Serial.
Cross TX to RX and join grounds. Do not connect a bare SIM800L UART directly
until its 2.8 V interface and the ESP32's 3.3 V signals have been matched.

## Power and assembly checks

- Identify the exact development board, DS18B20 waterproof probe, OLED breakout,
  SIM800L breakout, and power converter by part number or clear photographs.
- Verify that the DS18B20 is powered at 3.3 V and its DQ pull-up reaches 3.3 V,
  not a higher voltage on an ESP32 input. Check probe wire colors against its
  supplier, not a generic color convention.
- A bare SIM800L needs 3.4–4.4 V at VBAT (4.0 V recommended), with transmit
  bursts up to 2 A. Select a converter and source with sufficient margin and
  add low-ESR decoupling close to VBAT as described in the SIMCom hardware guide.
  A breakout may already contain some of this circuitry; inspect the actual one.
- Determine how the chosen breakout exposes PWRKEY and how it is started. A
  bare SIM800L requires a PWRKEY low pulse of more than one second for power-on.
- Verify common grounding, antenna, active SIM, SMS service, and local 2G band
  and coverage before attempting end-to-end messaging.

## Firmware state and SMS transport contract

VC-002 local Alert Policy A remains active with a 60-second reminder interval.
Sampling is every 2 seconds; temperature limits default to 2.0–8.0 °C.
The DallasTemperature request now starts a cooperative conversion. The loop
continues servicing modem UART while waiting 750 ms before reading the 12-bit
result. Sensor rediscovery still requires a fresh conversion before recovery.

VC-004 still generates board-independent SMS **events**: immediate on each
abnormal transition, every 5 minutes while abnormal, and once on recovery to
Normal. VC-005 queues those events and uses UART2 for cooperative SIM800L AT
communication. Copy `include/local_sms_config.example.h` to the Git-ignored
`include/local_sms_config.h` and set `SMS_RECIPIENT` to an international number
with an optional leading `+` and 6–15 digits. Missing or invalid configuration
disables SMS submission while local monitoring continues. Never commit or log
a real recipient, SIM identifier or credential.

`SmsOutbox` is a fixed eight-event queue. If full, it
evicts the oldest event and counts that loss so the newest state is retained.
Events at least 15 minutes old are discarded and counted as stale. Dequeuing
transfers an event into one separately owned active slot; it does **not** mark
an attempt or success. The transport permits at most two attempts per event,
at least 30 seconds apart. It checks `AT`, `ATE0`, `AT+CPIN?`, `AT+CREG?`, and
`AT+CMGF=1` before `AT+CMGS`. It accepts home and roaming registration.
After the `>` prompt it sends text and Ctrl-Z, then requires `+CMGS` and final
`OK` for `SUBMITTED`. That means modem acknowledgement, **not** recipient
delivery. The final response wait is cooperative and bounded at 65 seconds.
Explicit transient rejection may be retried once. Known permanent CMS errors
halt the transport in `FAIL` until configuration/operator intervention. A
timeout after Ctrl-Z is `AMBIGUOUS` and never retries that event. A pre-payload timeout sends ESC,
reprobes the modem, and observes retry spacing.

On reconnection the firmware waits for a fresh temperature sample, removes
obsolete queued states, and reconciles with the live state. Persistent high,
low or sensor-fault states can produce a current-state event even if historical
events expired. Recovery is sent only when an abnormal state in that episode
was previously acknowledged by the modem. A state change before payload
cancels the old request; after payload its outcome is observed before new-state
reconciliation. Ambiguous abnormal submissions suppress immediate synthetic
resend for five minutes; an ambiguous recovery is not regenerated for the same
episode. Equivalent reminders are coalesced while queued or active. Episode
history is RAM-only and is lost on reboot.

The OLED uses a compact 128×32 layout and reserves a small modem status field
(`OFF`, `INIT`, `WAIT`, `READY`, `SEND`, `ACCEPT`, `FAIL`, `UNCERT`). `ACCEPT`
means modem acknowledgement only. A display initialization failure leaves sensor and
Serial monitoring active. The buzzer is excluded. SD logging, Wi-Fi
notifications and voice calls are deferred and have no firmware dependency.

The prototype assumes an already powered modem and an unlocked SIM. It does
not drive PWRKEY or enter a SIM PIN. Text messages use short ASCII content; it
does not implement multipart SMS, delivery reports, persistent retry history,
or recipient delivery confirmation. Physical UART and SMS operation remain
unverified until tested with the chosen breakout, supply, SIM and network.

## Required physical validation

Before calling the prototype integrated, confirm boot with all peripherals
attached; sensor disconnect and fresh-conversion recovery; cold, hot and fault
display states; OLED address and geometry; modem supply voltage during transmit
bursts; PWRKEY startup; AT communication; SMS submission with a test SIM; and
continued temperature monitoring through a network outage. Record the exact
board and breakout models and update this provisional table accordingly.

## VC-007B1 sensor conversion timing (initial local verification)

The following paragraphs record the first local verification phase. Its Windows
execution block was real. The later remote verification and merge are recorded
below; the earlier restriction is not the current acceptance status.

The earlier acquisition loop captured `now` before rediscovery and conversion
request execution, then reused it as the conversion start. Discovery/request
time therefore counted toward the nominal 750 ms wait and could permit an early
read. Simply recording a newer start while still checking the older loop time
would introduce an unsigned-subtraction underflow hazard.

`include/sensor_conversion_timing.h` now owns only the conversion waiting state.
Its `start()` invokes the existing asynchronous request, then reads the live
32-bit clock after the request returns. `takeReady()` reads that clock again and
consumes readiness once, after unsigned elapsed time reaches 750 ms. Production
uses this shared gate directly; discovery and 12-bit resolution configuration
still precede each newly discovered sensor's request. No overlapping request or
duplicate completion is allowed. The existing two-second scheduling condition,
fault classification, policies, display layout and hardware configuration remain
unchanged. No blocking conversion wait was added.

Installed DallasTemperature 4.0.6 `requestTemperatures()` timestamps the command
after writing it, but unconditionally sets its broadcast result to true and
ignores the reset result. It does not provide a reliable request-failure signal.
The conservative post-return clock avoids dependence on this version-specific
return type. Existing invalid-reading handling remains responsible for faults;
`begin()` does not reset the asynchronous mode selected during setup.

`test/test_sensor_conversion_timing.cpp` covers normal/exact boundaries, synthetic
discovery and request delays, first acquisition, fault/fresh recovery, ordinary
rollover, stale-loop-time avoidance, overlap prevention and one-time completion.
It uses production's shared gate. Recovery/cadence callers are small host models,
not execution of Arduino `setup()`/`loop()`. Arithmetic assertions describe why the
old start would permit the delayed-discovery read at 1750 ms, while the corrected
gate should wait until 1910 ms. These assertions have not been verified at runtime.
One additional host-workflow step compiles and runs the timing suite; the six
existing steps and workflow triggers remain unchanged. No remote run was started.

Local verification on 5 December 2026: all seven host suites compiled with the
existing GCC 16.2.0 and workflow flags. Windows Application Control blocked
launches of the timing, logic and SMS-policy executables, corroborated by Code
Integrity events 3033/3077 and Smart App Control event 3118. The other four suites
were compiled only after the launch restriction was identified. Apparent zero
exit codes retained by PowerShell after failed launches are not runtime passes.
All new regression execution and complete existing-suite verification remain
blocked; security settings were not changed and blocked binaries were not retried.

The clean PlatformIO 6.2.0 `esp32dev` build compiled and linked successfully in
102.33 seconds: RAM 28,252 bytes (unchanged), flash 317,968 bytes (+4 versus VC-007A).
Existing OneWire warnings and the CSV test's range-loop-copy warning remain.
No implementation commit is permitted until all required host executions pass.
Physical sensor accuracy, conversion behavior, disconnect/rediscovery and runtime
responsiveness still require validation with the confirmed hardware. No physical
upload, sensor test, SMS operation or subsequent milestone was performed.

### VC-007B1 remote verification and accepted baseline

We later verified all seven suites through GitHub Actions without changing
Windows security settings. Push run
[47494705530](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47494705530)
passed for candidate `cb0063f8f19f6a35d610400293bfb70f453ce887`.
Pull-request run
[47496479440](https://github.com/Terence-Sseremba/vaccine-carrier-esp32/actions/runs/47496479440)
also passed all seven suites on the synthetic merge of that candidate with the
previous main. The owner merged PR #8, and local main was safely fast-forwarded
to `482feaa59c13edb1aaa9498b2413671cbd1b3f22`, tree
`c45c21dfac58facc103da595d865ce14a299559c`. This is the VC-007B2 baseline.
The Windows launches did not become successful retroactively. Remote execution
supplied the missing evidence. Physical sensor validation is still outstanding.

## VC-007B2 OLED availability and failure diagnostics

We previously treated `display.begin()` as device detection. Installed Adafruit
SSD1306 2.5.17 only reports its own initialization result, including framebuffer
allocation failure. Its command writes discard Wire acknowledgement results, and
`display()` returns void and also discards transfer results. Neither API confirms
that the display is connected or that the panel rendered our screen.

The firmware now begins Wire using our existing pins and checks only the existing
OLED address with an address-only transaction and STOP. It sets Wire's transfer
timeout to 50 ms, matching Arduino ESP32 3.3.12's default. `endTransmission(true)`
returns 0 on ACK, 2 on address NACK, 4 on other errors and 5 on timeout in this core.
A local diagnostic code 6 means Wire initialization failed; it is not a Wire
return code. No scan of other addresses, new pin or bus reset is introduced.

We call the display library only after the configured address acknowledges.
`begin(..., false, false)` leaves Wire configuration with our firmware and does
not request a reset pin. Our existing display object has no reset pin. Repeated
initialization reuses the library's existing 512-byte framebuffer when allocated.
Library initialization failure is reported separately from address failure.

`OledAvailability` in `include/oled_availability.h` shares the state and retry
policy between firmware and host tests. It starts Unknown and permits drawing
only in Ready. A failed probe makes it Unavailable. ACK followed by a rejected
library initialization makes it InitFailed. ACK plus accepted library init makes
it Ready, meaning only that those checks passed. Ready does not prove rendering.

There is at most one check opportunity every 5000 ms, measured from completion of
the previous synchronous attempt using unsigned 32-bit uptime. Both healthy
checks and unavailable retries use this spacing. A healthy ACK does not repeat
library initialization. After an observed fault, an ACK permits a fresh library
initialization. Failed initialization is retried at the same spacing. No catch-up
loop exists. This supports ordinary millis() rollover, provided elapsed time
between checks does not span a complete 32-bit wrap.

Serial reports the first result, state changes and changed probe failure codes.
Repeated identical results do not produce repeated application messages. Raw core
or library diagnostics may still be emitted by those dependencies. We suppress
drawing while unavailable. Recovery redraws the latest stored temperature/state;
the existing 128x32 screen content and normal sample-driven refresh stay intact.
Periodic health service is after sensor, modem and logging processing. OLED
startup failure has no application-level halt and does not skip other setup.

The check is diagnostic evidence only. Another device at the same address could
ACK. A failed screen write with continued address ACK is invisible through these
library APIs. We do not claim transfer verification or restored panel rendering.
Removal and replacement between checks may go unnoticed. A removal can remain
undetected until a later check, and writes may fail before then. No reset of the
ESP32/modem, SDA clock recovery, third-party patch or driver rewrite is attempted.

The application adds no waiting loop. The core passes the finite timeout to its
transfer/probe driver, but Wire and HAL locks use portMAX_DELAY. Display init and
refresh each make multiple synchronous calls. A 50 ms transfer timeout is not a
50 ms bound on an entire init, frame, service call or loop. The current firmware
has one Wire caller; contention, stuck hardware, scheduler behavior and real
latency still need physical validation. Monitoring/modem/logging remain reachable
when calls return, but no measured responsiveness or watchdog guarantee is made.

`test/test_oled_availability.cpp` covers first ACK, missing address, bus-init
failure, library-init failure after ACK, retry suppression/boundaries, rollover,
failure/recovery edges, duplicate diagnostics, completion-based spacing and a
minimal caller using existing classification, alert/SMS policy and logging.
Its assertions would reject early retries, blind initialization, repeated healthy
initialization and repeated state notifications. It tests the shared policy;
the caller models continued operations, not physical Wire/UART/SSD1306 behavior.
The workflow adds one compile-and-run step and keeps the existing seven steps,
feature/** push policy, pull_request trigger, runner and permissions unchanged.

Local OLED regression compilation succeeded without warnings using MSYS2 UCRT64
GCC 16.2.0. Its launch was blocked by Windows Application Control, confirmed by
Code Integrity events 3033/3077 and Smart App Control event 3118 naming the new
executable. No assertion execution is claimed. Blocked binaries were not retried,
and no security setting was changed. Required runtime verification remains open;
the implementation must remain uncommitted until separately authorized or verified.

All seven existing suites also compiled successfully with the workflow's existing
flags. They were not launched after the fresh OLED block confirmed the execution
restriction; their earlier remote passes do not verify this changed firmware.
The existing CSV range-loop-copy warning remains. The clean PlatformIO 6.2.0
esp32dev build passed compilation and linking in 129.80 seconds with Espressif32
8.0.0, Arduino ESP32 3.3.12, SSD1306 2.5.17 and GFX 1.13.0. RAM is 28,268 bytes
(+16 from VC-007B1); application flash is 318,544 bytes (+576). Existing OneWire
warnings remain; no new project-source warning was reported. No remote workflow,
commit, push, PR or physical OLED test was performed for VC-007B2.
