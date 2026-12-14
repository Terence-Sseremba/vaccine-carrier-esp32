#pragma once
#include "logging_core.h"
#include "sms_transport.h"

namespace logging {
// Latest observable transport diagnostics, not a stream of every modem outcome.
struct SmsSnapshot {
  uint8_t slot = 0;
  uint32_t attempts = 0, attemptId = 0;
  uint8_t attemptNumber = 0;
  uint32_t outcomeId = 0;
  SmsOutcome outcome = SmsOutcome::NOT_ATTEMPTED;
  int cms = -1; // Global modem diagnostic; not associated with outcomeId.
  uint32_t full = 0, stale = 0, obsolete = 0;
  static SmsSnapshot read(const SmsTransport& transport, uint8_t slot = 0) {
    SmsSnapshot s;
    s.slot = slot;
    s.attempts = transport.recipientAttempts(slot); s.attemptId = transport.recipientAttemptId(slot);
    s.attemptNumber = transport.recipientAttemptNumber(slot); s.outcomeId = transport.recipientOutcomeId(slot);
    s.outcome = transport.recipientOutcome(slot); s.cms = transport.lastCmsError();
    s.full = transport.droppedFull(); s.stale = transport.droppedStale();
    s.obsolete = transport.droppedObsolete();
    return s;
  }
};

// Explicit production placeholder. It never claims acceptance or accesses hardware.
class UnavailableSink : public Sink {
 public:
  WriteResult write(const Record&) override { return WriteResult::Unavailable; }
};

template<size_t Capacity = 16> class Coordinator {
 public:
  static constexpr uint32_t SERVICE_INTERVAL_MS = 1000U;
  bool begin(const char* bootId, uint32_t now) {
    if (started_) return false; // No accidental session reset or sequence reuse.
    factory_ = Factory(bootId);
    if (!factory_.ready()) { ++rejectedConstruction_; return false; }
    started_ = true;
    return event(now, Event::Boot, "uptime clock; boot identity best effort");
  }
  // Inputs are completed readings and decisions already produced by existing policy.
  void sample(float temperature, TempState state, const AlertDecision& alert,
              const SmsEvent& policy, uint32_t now) {
    if (!started_) { ++rejectedConstruction_; return; }
    const bool changed = !hasPrevious_ || state != previous_;
    if (changed) {
      if (hasPrevious_ && previous_ == TempState::SensorFault && state != TempState::SensorFault)
        event(now, Event::SensorRecovered, stateText(state));
      switch (state) {
        case TempState::SensorFault: event(now, Event::SensorError); break;
        case TempState::TooCold: event(now, Event::TemperatureLow); break;
        case TempState::TooHot: event(now, Event::TemperatureHigh); break;
        case TempState::Normal:
          if (hasPrevious_) event(now, Event::TemperatureRecovered);
          break;
      }
    }
    previous_ = state; hasPrevious_ = true;
    if (schedule_.due(now)) {
      Record record;
      Status status = Status::SensorError;
      switch (state) {
        case TempState::Normal: status = Status::Normal; break;
        case TempState::TooCold: status = Status::Low; break;
        case TempState::TooHot: status = Status::High; break;
        case TempState::SensorFault: break;
      }
      if (factory_.temperature(record, now, temperature, status, state != TempState::SensorFault))
        enqueue(record);
      else ++rejectedConstruction_;
    }
    if (alert.reminderDue) event(now, Event::AlertReminder, stateText(state));
    if (policy.kind != SmsEventKind::None) {
      const char* kind = policy.kind == SmsEventKind::AbnormalTransition ? "ABNORMAL_TRANSITION" :
          policy.kind == SmsEventKind::AbnormalReminder ? "ABNORMAL_REMINDER" : "RECOVERY";
      char details[96];
      const int n = std::snprintf(details, sizeof details, "kind=%s state=%s", kind, stateText(policy.state));
      if (n >= 0 && static_cast<size_t>(n) < sizeof details) event(now, Event::SmsPolicyEvent, details);
      else ++rejectedConstruction_;
    }
  }
  bool event(uint32_t now, Event kind, const char* details = "") {
    Record record;
    if (!started_ || !factory_.event(record, now, kind, details)) {
      ++rejectedConstruction_; return false;
    }
    return enqueue(record);
  }
  void observeSms(const SmsSnapshot& s, uint32_t now) {
    if (!started_) return;
    if (s.slot > 1) return;
    SmsSnapshot& previous = sms_[s.slot];
    char details[DETAILS_CAPACITY];
    if (s.attempts != previous.attempts) {
      std::snprintf(details, sizeof details, "slot=%s snapshot total=%lu latest_id=%lu attempt=%u",
           SmsTransport::recipientLabel(s.slot),
          static_cast<unsigned long>(s.attempts), static_cast<unsigned long>(s.attemptId),
          static_cast<unsigned>(s.attemptNumber));
      event(now, Event::SmsAttempt, details);
    }
    // Global CMS can change during unrelated registration/configuration commands.
    // Only an observed identity/outcome transition establishes a new outcome.
    // sms_ still tracks nonterminal states so observed retry transitions survive.
    if (s.outcomeId != previous.outcomeId || s.outcome != previous.outcome) {
      const char* result = nullptr;
      switch (s.outcome) {
        case SmsOutcome::SUBMITTED: result = "SUBMITTED_MODEM_ACK_ONLY"; break;
        case SmsOutcome::REJECTED: result = "REJECTED"; break;
        case SmsOutcome::AMBIGUOUS: result = "AMBIGUOUS"; break;
        case SmsOutcome::DEFERRED: result = "DEFERRED"; break;
        case SmsOutcome::EXPIRED: result = "EXPIRED"; break;
        default: break;
      }
      if (result) {
        std::snprintf(details, sizeof details, "slot=%s snapshot id=%lu outcome=%s",
            SmsTransport::recipientLabel(s.slot),
            static_cast<unsigned long>(s.outcomeId), result);
        event(now, s.outcome == SmsOutcome::SUBMITTED ? Event::SmsSubmitted : Event::SmsFailed, details);
      }
    }
    if (s.slot == 0 && (s.full != previous.full || s.stale != previous.stale || s.obsolete != previous.obsolete)) {
      std::snprintf(details, sizeof details, "snapshot full=%lu stale=%lu obsolete=%lu",
          static_cast<unsigned long>(s.full), static_cast<unsigned long>(s.stale),
          static_cast<unsigned long>(s.obsolete));
      event(now, Event::SmsQueueLoss, details);
    }
    previous = s;
  }
  // At most one synchronous sink call per second. The sink's latency is unbounded
  // by this API; do not infer physical SD timing from an immediate fake sink.
  bool service(Sink& sink, uint32_t now) {
    if (!started_ || !queue_.size()) return false;
    if (serviced_ && uint32_t(now - lastService_) < SERVICE_INTERVAL_MS) return false;
    serviced_ = true; lastService_ = now;
    size_t required;
    lastFormat_ = formatCsv(*queue_.front(), csv_, sizeof csv_, required);
    if (lastFormat_ != FormatResult::Ok) { ++formatFailures_; return false; }
    const Health before = queue_.health();
    const WriteResult result = queue_.service(sink);
    if (result == WriteResult::Accepted) ++accepted_;
    else if (result == WriteResult::Unavailable) ++unavailable_;
    // One health-edge event only; no retry/event storm on repeated failures.
    if (result != WriteResult::InProgress && queue_.health() != before) {
      if (result != WriteResult::Accepted)
        event(now, Event::StorageFailure, result == WriteResult::Failed ? "write failed" : "unavailable");
      else if (before == Health::Failed || before == Health::Unavailable)
        event(now, Event::StorageRecovered, "acceptance observed; durability unknown");
    }
    return true;
  }
  size_t queued() const { return queue_.size(); }
  const Record* front() const { return queue_.front(); }
  uint64_t dropped() const { return queue_.dropped(); }
  uint64_t rejectedQueue() const { return rejectedQueue_; }
  uint64_t rejectedConstruction() const { return rejectedConstruction_; }
  uint64_t formatFailures() const { return formatFailures_; }
  uint64_t accepted() const { return accepted_; }
  uint64_t unavailable() const { return unavailable_; }
  uint64_t failed() const { return queue_.writeFailures(); }
  Health health() const { return queue_.health(); }
  const char* healthText() const {
    switch (health()) {
      case Health::Unknown: return "UNKNOWN";
      case Health::Unavailable: return "UNAVAILABLE";
      case Health::Failed: return "FAILED";
      case Health::Healthy: return "ACCEPTING";
    }
    return "UNKNOWN";
  }
 private:
  bool enqueue(const Record& record) {
    const bool accepted = queue_.push(record);
    if (!accepted) ++rejectedQueue_;
    return accepted;
  }
  Factory factory_{""};
  Schedule schedule_;
  Queue<Capacity> queue_;
  SmsSnapshot sms_[2];
  TempState previous_ = TempState::SensorFault;
  bool started_ = false, hasPrevious_ = false, serviced_ = false;
  uint32_t lastService_ = 0;
  uint64_t rejectedConstruction_ = 0, rejectedQueue_ = 0, formatFailures_ = 0;
  uint64_t accepted_ = 0, unavailable_ = 0;
  FormatResult lastFormat_ = FormatResult::Ok;
  char csv_[512] = {};
};
} // namespace logging
