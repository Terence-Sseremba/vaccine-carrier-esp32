#include "logging_coordinator.h"
#include "config.h"
#include <cassert>
#include <string>
#include <vector>

using namespace logging;
// Host-only test double. Nonacceptance never claims that bytes were persisted.
struct FakeStorage : Sink {
  WriteResult result = WriteResult::Accepted;
  std::vector<Record> attempts, records;
  WriteResult write(const Record& r) override {
    attempts.push_back(r);
    if (result == WriteResult::Accepted) records.push_back(r);
    return result;
  }
};
static const AlertDecision quiet{false, false, false};
template<size_t N> static void drain(Coordinator<N>& c, FakeStorage& s, uint32_t now = 100000) {
  s.result = WriteResult::Accepted;
  for (unsigned i = 0; i < 200 && c.queued(); ++i, now += 1000) c.service(s, now);
  assert(c.queued() == 0);
}
static size_t count(const FakeStorage& s, Event event) {
  size_t n = 0;
  for (const auto& r : s.records) if (r.kind == Kind::Event && r.event == event) ++n;
  return n;
}
static size_t temperatures(const FakeStorage& s) {
  size_t n = 0;
  for (const auto& r : s.records) if (r.kind == Kind::Temperature) ++n;
  return n;
}
static bool same(const Record& a, const Record& b) {
  char aa[512], bb[512]; size_t n;
  assert(formatCsv(a, aa, sizeof aa, n) == FormatResult::Ok);
  assert(formatCsv(b, bb, sizeof bb, n) == FormatResult::Ok);
  return std::string(aa) == bb;
}
struct TestUart : SmsUart {
  std::string sent;
  void write(const char* data, size_t length) override { sent.append(data, length); }
  void writeByte(uint8_t value) override { sent.push_back(static_cast<char>(value)); }
};
static void reply(SmsTransport& transport, TestUart& uart, const char* text, uint32_t now) {
  while (*text) transport.onByte(*text++, now, uart);
}
static void submissionThenRegistrationError() {
  SmsTransport transport("+12025550123"); TestUart uart;
  const char* commands[] = {"AT\r", "ATE0\r", "AT+CPIN?\r", "AT+CREG?\r", "AT+CMGF=1\r"};
  const char* replies[] = {"OK\r\n", "OK\r\n", "+CPIN: READY\r\nOK\r\n",
      "+CREG: 0,1\r\nOK\r\n", "OK\r\n"};
  for (size_t i = 0; i < 5; ++i) {
    uart.sent.clear(); transport.tick(0, uart); assert(uart.sent == commands[i]);
    reply(transport, uart, replies[i], 0);
  }
  transport.onSample(TempState::TooHot, {}, 0, uart);
  uart.sent.clear(); transport.tick(1, uart);
  assert(uart.sent.find("AT+CMGS=") == 0);
  reply(transport, uart, "> ", 1);
  reply(transport, uart, "+CMGS: 7\r\nOK\r\n", 2);
  const SmsSnapshot submitted = SmsSnapshot::read(transport);
  assert(submitted.outcome == SmsOutcome::SUBMITTED && submitted.attempts == 1);
  assert(submitted.outcomeId != 0 && submitted.cms == -1);
  Coordinator<> coordinator; FakeStorage storage; assert(coordinator.begin("real-transport", 0));
  coordinator.observeSms(submitted, 2);
  // A later registration error changes only global diagnostics, not SMS outcome.
  transport.tick(30000, uart); uart.sent.clear(); transport.tick(30001, uart);
  assert(uart.sent == "AT+CREG?\r");
  reply(transport, uart, "+CMS ERROR: 500\r\n", 30002);
  const SmsSnapshot registrationError = SmsSnapshot::read(transport);
  assert(registrationError.cms == 500 && registrationError.outcomeId == submitted.outcomeId);
  assert(registrationError.outcome == submitted.outcome && registrationError.attempts == submitted.attempts);
  coordinator.observeSms(registrationError, 30002);
  coordinator.observeSms(registrationError, 30003);
  drain(coordinator, storage, 40000);
  assert(count(storage, Event::SmsSubmitted) == 1); // Regression: old code emits two.
  assert(count(storage, Event::SmsAttempt) == 1 && count(storage, Event::SmsFailed) == 0);
  assert(storage.records.size() == 3 && coordinator.dropped() == 0);
  const auto& outcome = storage.records[2];
  assert(outcome.event == Event::SmsSubmitted && outcome.sequence == 3 && outcome.uptimeMs == 2);
  assert(std::string(outcome.details) == "slot=A snapshot id=" + std::to_string(submitted.outcomeId) +
      " outcome=SUBMITTED_MODEM_ACK_ONLY");
  for (size_t i = 0; i < storage.records.size(); ++i) {
    assert(storage.records[i].sequence == i + 1);
    assert(std::string(storage.records[i].bootId) == "real-transport");
  }
}
int main() {
  Coordinator<> progress; FakeStorage progressSink;
  assert(progress.begin("progress", 0));
  progressSink.result = WriteResult::Failed;
  assert(progress.service(progressSink, 0));
  const auto progressPending = progress.queued();
  progressSink.result = WriteResult::InProgress;
  assert(!progress.service(progressSink, 999));
  assert(progress.service(progressSink, 1000) && progress.service(progressSink, 2000));
  assert(progress.queued() == progressPending && progress.health() == Health::Failed);
  assert(progress.failed() == 1 && progress.accepted() == 0 && progress.unavailable() == 0);
  progressSink.result = WriteResult::Accepted;
  assert(progress.service(progressSink, 3000));
  drain(progress, progressSink, 4000);
  assert(count(progressSink, Event::StorageFailure) == 1);
  assert(count(progressSink, Event::StorageRecovered) == 1);

  submissionThenRegistrationError();
  static_assert(READ_INTERVAL_MS == 2000U, "Existing monitoring interval");
  static_assert(DEFAULT_INTERVAL_MS == 30000U, "Approved logging interval");
  // First completed sample; inclusive boundaries and every status mapping.
  for (float value : {2.0f, 8.0f, 1.0f, 9.0f, -127.0f, 85.0f}) {
    Coordinator<> c; FakeStorage s;
    assert(c.begin("test-boot", 0));
    const auto state = classifyTemperature(value);
    c.sample(value, state, quiet, {}, 750);
    drain(c, s);
    assert(temperatures(s) == 1 && count(s, Event::Boot) == 1);
    assert(count(s, Event::SensorRecovered) == 0 && count(s, Event::TemperatureRecovered) == 0);
    for (const auto& r : s.records) if (r.kind == Kind::Temperature) {
      const auto expected = state == TempState::Normal ? Status::Normal :
          state == TempState::TooCold ? Status::Low : state == TempState::TooHot ? Status::High : Status::SensorError;
      assert(r.status == expected && r.uptimeMs == 750);
      assert(r.valid == (state != TempState::SensorFault));
      char row[512]; size_t n;
      assert(formatCsv(r, row, sizeof row, n) == FormatResult::Ok);
      if (!r.valid) assert(std::string(row).find(",,SENSOR_ERROR,0\r\n") != std::string::npos);
    }
    assert(count(s, Event::SensorError) == (state == TempState::SensorFault ? 1U : 0U));
    assert(count(s, Event::TemperatureLow) == (state == TempState::TooCold ? 1U : 0U));
    assert(count(s, Event::TemperatureHigh) == (state == TempState::TooHot ? 1U : 0U));
  }
  // Every directed transition, including fault-to-LOW/HIGH, no intermediate NORMAL.
  const TempState states[] = {TempState::Normal, TempState::TooCold, TempState::TooHot, TempState::SensorFault};
  for (auto from : states) for (auto to : states) {
    Coordinator<> c; FakeStorage s; assert(c.begin("transitions", 0));
    c.sample(4, from, quiet, {}, 750); drain(c, s, 1000); s.records.clear();
    c.sample(4, to, quiet, {}, 2750); drain(c, s, 10000);
    std::vector<Event> events;
    for (const auto& r : s.records) { assert(r.kind == Kind::Event); events.push_back(r.event); }
    std::vector<Event> expected;
    if (from != to) {
      if (from == TempState::SensorFault && to != TempState::SensorFault) expected.push_back(Event::SensorRecovered);
      expected.push_back(to == TempState::Normal ? Event::TemperatureRecovered :
          to == TempState::TooCold ? Event::TemperatureLow : to == TempState::TooHot ? Event::TemperatureHigh : Event::SensorError);
    }
    assert(events == expected);
  }
  // Completed measurements keep their two-second cadence; logging consumes 1/15.
  Coordinator<> periodic; FakeStorage periodicSink; assert(periodic.begin("periodic", 0));
  for (uint32_t i = 0; i <= 30; ++i) {
    const uint32_t now = 750 + i * READ_INTERVAL_MS;
    periodic.sample(4, TempState::Normal, quiet, {}, now);
    periodic.service(periodicSink, now);
  }
  drain(periodic, periodicSink);
  assert(temperatures(periodicSink) == 3);
  std::vector<uint32_t> times;
  uint64_t sequence = 0;
  for (const auto& r : periodicSink.records) {
    assert(r.sequence == ++sequence && std::string(r.bootId) == "periodic");
    if (r.kind == Kind::Temperature) times.push_back(r.uptimeMs);
  }
  assert((times == std::vector<uint32_t>{750, 30750, 60750}));
  Coordinator<> rollover; FakeStorage rolloverSink;
  assert(rollover.begin("wrap", UINT32_MAX - 10000));
  rollover.sample(4, TempState::Normal, quiet, {}, UINT32_MAX - 10000);
  rollover.sample(4, TempState::Normal, quiet, {}, 19998);
  rollover.sample(4, TempState::Normal, quiet, {}, 19999);
  drain(rollover, rolloverSink);
  assert(temperatures(rolloverSink) == 2);

  // No policy mutations: callers' existing trackers remain the sole decision makers.
  Coordinator<4> offline; FakeStorage unavailable; unavailable.result = WriteResult::Unavailable;
  assert(offline.begin("offline", 0));
  AlertTracker alerts, baselineAlerts; SmsPolicyTracker policy, baselinePolicy;
  for (uint32_t i = 0; i <= 160; ++i) {
    const uint32_t now = i * READ_INTERVAL_MS;
    const float value = i < 155 ? 9.0f : 4.0f;
    const auto state = classifyTemperature(value);
    const auto alert = updateAlert(alerts, state, now, ALERT_REPEAT_MS);
    const auto sms = updateSmsPolicy(policy, state, now, SMS_REPEAT_MS);
    const auto baselineAlert = updateAlert(baselineAlerts, state, now, ALERT_REPEAT_MS);
    const auto baselineSms = updateSmsPolicy(baselinePolicy, state, now, SMS_REPEAT_MS);
    offline.sample(value, state, alert, sms, now); offline.service(unavailable, now);
    assert(alert.stateChanged == baselineAlert.stateChanged && alert.alarmActive == baselineAlert.alarmActive);
    assert(alert.reminderDue == baselineAlert.reminderDue && sms.kind == baselineSms.kind);
    assert(sms.state == baselineSms.state && sms.occurredAtMs == baselineSms.occurredAtMs);
  }
  assert(offline.dropped() > 0 && offline.rejectedQueue() > 0 && offline.queued() == 4);
  assert(offline.front()->event == Event::Boot);

  Coordinator<> reminders; FakeStorage reminderSink; assert(reminders.begin("reminders", 0));
  const AlertDecision reminder{false, true, true};
  const SmsEvent smsReminder{SmsEventKind::AbnormalReminder, TempState::TooHot, 60000};
  reminders.sample(9, TempState::TooHot, reminder, smsReminder, 60000);
  drain(reminders, reminderSink);
  assert(count(reminderSink, Event::AlertReminder) == 1 && count(reminderSink, Event::SmsPolicyEvent) == 1);
  assert(reminderSink.records.size() == 5);
  assert(reminderSink.records[0].event == Event::Boot && reminderSink.records[1].event == Event::TemperatureHigh);
  assert(reminderSink.records[2].kind == Kind::Temperature);
  assert(reminderSink.records[3].event == Event::AlertReminder);
  assert(std::string(reminderSink.records[3].details) == "HIGH TEMP");
  assert(reminderSink.records[4].event == Event::SmsPolicyEvent);
  assert(std::string(reminderSink.records[4].details) == "kind=ABNORMAL_REMINDER state=HIGH TEMP");
  for (size_t i = 0; i < reminderSink.records.size(); ++i) assert(reminderSink.records[i].sequence == i + 1);

  // Nonacceptance retains exact identity; service throttles repeats across wrap.
  Coordinator<> recovery; FakeStorage storage; assert(recovery.begin("recovery", 0));
  const Record original = *recovery.front();
  assert(recovery.health() == Health::Unknown);
  storage.result = WriteResult::Unavailable;
  const uint32_t nearWrap = UINT32_MAX - 500;
  assert(recovery.service(storage, nearWrap));
  assert(recovery.health() == Health::Unavailable && recovery.unavailable() == 1);
  assert(!recovery.service(storage, nearWrap) && !recovery.service(storage, 498));
  assert(storage.attempts.size() == 1 && same(*recovery.front(), original));
  storage.result = WriteResult::Failed;
  assert(recovery.service(storage, 499) && recovery.failed() == 1);
  assert(same(*recovery.front(), original) && same(storage.attempts.back(), original));
  storage.result = WriteResult::Accepted;
  assert(recovery.service(storage, 1499));
  assert(same(storage.records.front(), original));
  drain(recovery, storage, 2499);
  assert(count(storage, Event::StorageRecovered) == 1);
  sequence = 0;
  for (const auto& r : storage.records) assert(r.sequence > sequence && (sequence = r.sequence));
  const auto calls = storage.attempts.size();
  assert(!recovery.service(storage, 1000000) && storage.attempts.size() == calls);
  assert(recovery.health() == Health::Healthy && recovery.accepted() == storage.records.size());
  Coordinator<> empty; FakeStorage emptySink;
  assert(!empty.service(emptySink, 0) && empty.health() == Health::Unknown);

  // Protected events survive routine overflow; all-important rejects are counted.
  Coordinator<3> pressure; assert(pressure.begin("pressure", 0));
  pressure.sample(4, TempState::Normal, quiet, {}, 0);
  assert(pressure.event(1, Event::TemperatureHigh));
  assert(pressure.event(2, Event::TemperatureLow)); // Evicts routine temperature.
  assert(pressure.dropped() == 1 && pressure.rejectedQueue() == 0);
  assert(!pressure.event(3, Event::SensorError));
  assert(pressure.dropped() == 2 && pressure.rejectedQueue() == 1);
  FakeStorage pressureSink; drain(pressure, pressureSink);
  assert(temperatures(pressureSink) == 0 && count(pressureSink, Event::TemperatureHigh) == 1);
  assert(count(pressureSink, Event::TemperatureLow) == 1 && count(pressureSink, Event::SensorError) == 0);

  // Snapshot observations are deduplicated by observed values, not fabricated history.
  Coordinator<> observed; FakeStorage observedSink; assert(observed.begin("observed", 0));
  SmsSnapshot snapshot;
  observed.observeSms(snapshot, 1);
  snapshot.attempts = 3; snapshot.attemptId = 9; snapshot.attemptNumber = 2;
  snapshot.outcomeId = 9; snapshot.outcome = SmsOutcome::SUBMITTED;
  snapshot.full = 2; observed.observeSms(snapshot, 2); observed.observeSms(snapshot, 3);
  snapshot.outcome = SmsOutcome::AMBIGUOUS; snapshot.cms = 500; observed.observeSms(snapshot, 4);
  drain(observed, observedSink);
  assert(count(observedSink, Event::SmsAttempt) == 1 && count(observedSink, Event::SmsSubmitted) == 1);
  assert(count(observedSink, Event::SmsFailed) == 1 && count(observedSink, Event::SmsQueueLoss) == 1);
  for (const auto& r : observedSink.records) if (r.event == Event::SmsSubmitted)
    assert(std::string(r.details).find("MODEM_ACK_ONLY") != std::string::npos);
  Coordinator<> rejected;
  assert(!rejected.begin("", 0) && rejected.rejectedConstruction() == 1);
  assert(rejected.begin("retry-init", 0) && !rejected.begin("new-session", 1));
  assert(!rejected.event(1, Event::Boot, std::string(DETAILS_CAPACITY, 'x').c_str()));
  assert(rejected.rejectedConstruction() == 2 && rejected.front()->sequence == 1);

  // Same identity/outcome with CMS-only changes must not consume another sequence.
  Coordinator<> identities; FakeStorage identitySink; assert(identities.begin("identities", 0));
  SmsSnapshot id;
  id.outcomeId = 10; id.outcome = SmsOutcome::SUBMITTED;
  identities.observeSms(id, 1); identities.observeSms(id, 2);
  id.cms = 500; identities.observeSms(id, 3); identities.observeSms(id, 4);
  id.outcomeId = 11; identities.observeSms(id, 5); // New ID, same outcome is genuine.
  id.outcome = SmsOutcome::REJECTED; identities.observeSms(id, 6); // Same ID, new outcome.
  id.cms = 304; identities.observeSms(id, 7);
  // Attempts remain independently observable even if a terminal outcome is unchanged.
  id.attempts = 1; id.attemptId = 11; id.attemptNumber = 1; identities.observeSms(id, 8);
  id.attempts = 2; id.attemptNumber = 2; identities.observeSms(id, 9);
  id.outcome = SmsOutcome::IN_PROGRESS; identities.observeSms(id, 10);
  id.outcome = SmsOutcome::REJECTED; identities.observeSms(id, 11); // Observed retry outcome.
  identities.observeSms(id, 12);
  drain(identities, identitySink);
  const Event exactEvents[] = {Event::Boot, Event::SmsSubmitted, Event::SmsSubmitted,
      Event::SmsFailed, Event::SmsAttempt, Event::SmsAttempt, Event::SmsFailed};
  const char* exactDetails[] = {"uptime clock; boot identity best effort",
      "slot=A snapshot id=10 outcome=SUBMITTED_MODEM_ACK_ONLY", "slot=A snapshot id=11 outcome=SUBMITTED_MODEM_ACK_ONLY",
      "slot=A snapshot id=11 outcome=REJECTED", "slot=A snapshot total=1 latest_id=11 attempt=1",
      "slot=A snapshot total=2 latest_id=11 attempt=2", "slot=A snapshot id=11 outcome=REJECTED"};
  assert(identitySink.records.size() == 7);
  for (size_t i = 0; i < 7; ++i) {
    const auto& r = identitySink.records[i];
    assert(r.kind == Kind::Event && r.event == exactEvents[i] && r.sequence == i + 1);
    assert(std::string(r.details) == exactDetails[i]);
  }

  // Independent recipient observations never turn A's outcome into B's.
  Coordinator<> dualLog; FakeStorage dualSink; assert(dualLog.begin("dual-log", 0));
  SmsSnapshot a, b;
  a.slot = 0; a.attempts = 1; a.attemptId = 42; a.attemptNumber = 1;
  a.outcomeId = 42; a.outcome = SmsOutcome::SUBMITTED;
  b.slot = 1; b.attempts = 1; b.attemptId = 42; b.attemptNumber = 1;
  b.outcomeId = 42; b.outcome = SmsOutcome::REJECTED;
  dualLog.observeSms(a, 1); dualLog.observeSms(b, 2);
  dualLog.observeSms(a, 3); dualLog.observeSms(b, 3);
  drain(dualLog, dualSink);
  assert(count(dualSink, Event::SmsAttempt) == 2);
  assert(count(dualSink, Event::SmsSubmitted) == 1);
  assert(count(dualSink, Event::SmsFailed) == 1);
  bool sawA = false, sawB = false;
  for (const auto& r : dualSink.records) {
    const std::string details(r.details);
    assert(details.find("1202555") == std::string::npos);
    if (r.event == Event::SmsSubmitted) sawA = details.find("slot=A") != std::string::npos;
    if (r.event == Event::SmsFailed) sawB = details.find("slot=B") != std::string::npos;
  }
  assert(sawA && sawB);

  // Formatter failure is diagnostic, throttled, and never removes the bad row.
  Coordinator<> formatting; FakeStorage formatSink; assert(formatting.begin("formatting", 0));
  formatting.sample(1000001.0f, TempState::TooHot, quiet, {}, 0);
  assert(formatting.service(formatSink, 0)); // BOOT
  assert(formatting.service(formatSink, 1000)); // HIGH event
  const Record badRow = *formatting.front(); const size_t pending = formatting.queued();
  const size_t sinkCalls = formatSink.attempts.size();
  assert(!formatting.service(formatSink, 2000) && formatting.formatFailures() == 1);
  assert(!formatting.service(formatSink, 2000) && !formatting.service(formatSink, 2999));
  assert(formatting.formatFailures() == 1 && !formatting.service(formatSink, 3000));
  assert(formatting.formatFailures() == 2 && formatting.queued() == pending);
  assert(formatting.front()->sequence == badRow.sequence && formatting.front()->temperatureC == badRow.temperatureC);
  assert(formatSink.attempts.size() == sinkCalls && formatting.accepted() == 2);
  assert(formatting.failed() == 0 && formatting.unavailable() == 0 && formatting.dropped() == 0);
  return 0;
}
