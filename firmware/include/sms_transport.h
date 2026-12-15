#pragma once

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "sim800_protocol.h"
#include "sms_policy.h"

enum class SmsOutcome {
  NOT_ATTEMPTED, IN_PROGRESS, SUBMITTED, REJECTED, AMBIGUOUS, DEFERRED, EXPIRED
};

struct SmsTransportSettings {
  uint32_t commandTimeoutMs = 5000U;
  uint32_t promptTimeoutMs = 10000U;
  uint32_t submitTimeoutMs = 65000U;
  uint32_t drainTimeoutMs = 65000U;
  uint32_t retryDelayMs = 30000U;
  uint32_t pollDelayMs = 5000U;
  uint32_t registrationCheckMs = 30000U;
};

class SmsUart {
 public:
  virtual ~SmsUart() = default;
  virtual void write(const char* data, size_t length) = 0;
  virtual void writeByte(uint8_t byte) = 0;
};

// Fixed-memory cooperative transport. Caller feeds all received bytes and calls
// tick often; neither operation waits for the modem. There is one owned active
// event in addition to VC-004's eight queued events.
class SmsTransport {
 public:
  enum class Phase { Disabled, Probe, Echo, Sim, Registration, TextMode,
                     Ready, Prompt, Submission, Backoff, Fault, Drain };

  explicit SmsTransport(const char* recipient,
                        SmsTransportSettings settings = {})
      : SmsTransport(recipient, "", settings) {}

  SmsTransport(const char* a, const char* b, SmsTransportSettings settings = {})
      : settings_(settings) {
    configure(0, a); configure(1, b);
    if (recipients_[0].number[0] &&
        strcmp(recipients_[0].number, recipients_[1].number) == 0)
      recipients_[1].number[0] = 0;
    phase_ = enabledMask() ? Phase::Probe : Phase::Disabled;
  }

  static bool validRecipient(const char* value) {
    if (!value) return false;
    size_t digits = 0;
    for (size_t i = 0; i < 17; ++i) {
      if (!value[i]) return digits >= 6 && digits <= 15;
      if (i == 0 && value[i] == '+') continue;
      if (value[i] < '0' || value[i] > '9') return false;
      ++digits;
    }
    return false;
  }

  Phase phase() const { return phase_; }
  bool enabled() const { return phase_ != Phase::Disabled; }
  bool ready() const { return phase_ == Phase::Ready && !awaitingFresh_; }
  const char* statusLabel() const {
    switch (phase_) {
      case Phase::Disabled: return "OFF";
      case Phase::Probe: case Phase::Echo: case Phase::Sim: return "INIT";
      case Phase::Registration: case Phase::TextMode: case Phase::Backoff: return "WAIT";
      case Phase::Ready: return awaitingFresh_ ? "WAIT" : "READY";
      case Phase::Prompt: case Phase::Submission: return "SEND";
      case Phase::Fault: return "FAIL";
      case Phase::Drain: return "WAIT";
    }
    return "WAIT";
  }
  uint8_t queued() const { return outbox_.count; }
  uint32_t droppedFull() const { return outbox_.droppedFull; }
  uint32_t droppedStale() const { return outbox_.droppedStale; }
  uint32_t droppedObsolete() const { return outbox_.droppedObsolete; }
  uint32_t parserOverflows() const { return parserOverflows_; }
  uint32_t reconnects() const { return reconnects_; }
  uint32_t textModeFailures() const { return textModeFailures_; }
  SmsOutcome lastOutcome() const { return lastOutcome_; }
  uint32_t lastOutcomeId() const { return lastOutcomeId_; }
  int lastCmsError() const { return lastCmsError_; }
  uint8_t activeAttempts() const { return active_ ? recipients_[target_].attempts : 0; }
  uint32_t activeEventId() const { return active_ ? activeEvent_.id : 0; }
  uint32_t totalAttempts() const { return totalAttempts_; }
  uint32_t lastAttemptEventId() const { return lastAttemptEventId_; }
  uint8_t lastAttemptNumber() const { return lastAttemptNumber_; }
  bool hasActive() const { return active_; }
  static const char* recipientLabel(uint8_t slot) { return slot == 0 ? "A" : slot == 1 ? "B" : "?"; }
  bool recipientEnabled(uint8_t slot) const { return slot < 2 && recipients_[slot].number[0]; }
  SmsOutcome recipientOutcome(uint8_t slot) const { return recipients_[slot].outcome; }
  uint32_t recipientOutcomeId(uint8_t slot) const { return recipients_[slot].outcomeId; }
  uint32_t recipientEpisode(uint8_t slot) const { return recipients_[slot].outcomeEpisode; }
  uint32_t recipientAttempts(uint8_t slot) const { return recipients_[slot].totalAttempts; }
  uint32_t recipientAttemptId(uint8_t slot) const { return recipients_[slot].attemptId; }
  uint8_t recipientAttemptNumber(uint8_t slot) const { return recipients_[slot].attemptNumber; }
  uint8_t lastRecipient() const { return lastRecipient_; }

  void onSample(TempState state, SmsEvent event, uint32_t now, SmsUart& io) {
    const bool changed = hasLive_ && live_ != state;
    if (state != TempState::Normal && (!hasLive_ || live_ == TempState::Normal)) ++episode_;
    live_ = state;
    hasLive_ = true;
    lastSampleAt_ = now;

    if (changed && active_ && activeEvent_.state != state && phase_ != Phase::Submission) {
      const bool cancelPrompt = phase_ == Phase::Prompt;
      if (cancelPrompt) io.writeByte(0x1B);  // ESC, before payload only.
      finishPending(SmsOutcome::DEFERRED, now);
      if (cancelPrompt) drain(now);
    }
    discardStaleSmsEvents(outbox_, now);
    discardObsoleteSmsEvents(outbox_, state, episode_, recoveryMask() != 0);
    if (event.kind != SmsEventKind::None && phase_ != Phase::Disabled) {
      event.id = nextId_++;
      event.episode = episode_;
      event.recipients = eligibleMask(event.kind, now);
      if (event.recipients) {
        enqueueSmsEvent(outbox_, event, now);
      }
    }
    if (phase_ == Phase::Ready && awaitingFresh_) {
      awaitingFresh_ = false;
      reconcile(now);
    } else if (phase_ == Phase::Ready && changed) {
      reconcile(now);
    }
  }

  void onByte(char byte, uint32_t now, SmsUart& io) {
    if (phase_ == Phase::Disabled || phase_ == Phase::Fault) return;
    const AtReply reply = parser_.feed(byte);
    if (reply.kind == AtReplyKind::None || reply.kind == AtReplyKind::Other) return;
    if (reply.kind == AtReplyKind::Overflow) { ++parserOverflows_; return; }
    // AT replies carry no transaction identity. Never assign an unresolved old
    // terminal response to the next recipient. With no terminal response, fail
    // closed in Drain; monitoring and the bounded event queue keep running.
    if (phase_ == Phase::Drain) {
      // UART service runs before tick in the production loop. A terminal that
      // arrives at or after the deadline cannot reopen this timed-out session.
      if (uint32_t(now - since_) >= settings_.drainTimeoutMs) {
        phase_ = Phase::Fault;
        parser_.reset();
        return;
      }
      if (reply.kind == AtReplyKind::Ok || reply.kind == AtReplyKind::Error ||
          reply.kind == AtReplyKind::CmsError) backoff(now, Phase::Probe);
      return;
    }
    if (phase_ == Phase::Ready && reply.kind == AtReplyKind::NotRegistered) {
      backoff(now, Phase::Registration);
      return;
    }
    if (!waiting_) return;
    if (reply.kind == AtReplyKind::CmsError || reply.kind == AtReplyKind::Error) {
      lastCmsError_ = reply.kind == AtReplyKind::CmsError ? reply.code : -1;
      const bool permanent = reply.kind == AtReplyKind::CmsError &&
          (reply.code == 304 || reply.code == 305 || reply.code == 330);
      if (phase_ == Phase::Prompt || phase_ == Phase::Submission) {
        rejectActive(now, permanent);
      } else {
        if (phase_ == Phase::TextMode) textModeFailures_++;
        backoff(now, Phase::Probe);
      }
      return;
    }
    switch (phase_) {
      case Phase::Probe:
        if (reply.kind == AtReplyKind::Ok) advance(Phase::Echo);
        break;
      case Phase::Echo:
        if (reply.kind == AtReplyKind::Ok) advance(Phase::Sim);
        break;
      case Phase::Sim:
        if (reply.kind == AtReplyKind::SimReady) simReady_ = true;
        if (reply.kind == AtReplyKind::SimNotReady) simReady_ = false;
        if (reply.kind == AtReplyKind::Ok) {
          if (simReady_) advance(Phase::Registration);
          else backoff(now, Phase::Sim);
        }
        break;
      case Phase::Registration:
        if (reply.kind == AtReplyKind::RegisteredHome ||
            reply.kind == AtReplyKind::RegisteredRoaming) registered_ = true;
        if (reply.kind == AtReplyKind::NotRegistered) registered_ = false;
        if (reply.kind == AtReplyKind::Ok) {
          if (registered_) { lastRegistrationAt_ = now; advance(Phase::TextMode); }
          else backoff(now, Phase::Registration);
        }
        break;
      case Phase::TextMode:
        if (reply.kind == AtReplyKind::Ok) {
          advance(Phase::Ready);
          awaitingFresh_ = true;
          ++reconnects_;
        }
        break;
      case Phase::Prompt:
        if (reply.kind == AtReplyKind::Prompt && active_) {
          const char* body = messageBody(activeEvent_);
          io.write(body, strlen(body));
          io.writeByte(0x1A);
          phase_ = Phase::Submission;
          since_ = now;
          cmgsSeen_ = false;
          parser_.reset();
        }
        break;
      case Phase::Submission:
        if (reply.kind == AtReplyKind::Cmgs) cmgsSeen_ = true;
        if (reply.kind == AtReplyKind::Ok && cmgsSeen_) {
          finish(target_, SmsOutcome::SUBMITTED, now);
          advance(Phase::Ready);
          reconcile(now);
        }
        break;
      default: break;
    }
  }

  void tick(uint32_t now, SmsUart& io) {
    if (phase_ == Phase::Disabled) return;
    discardStaleSmsEvents(outbox_, now);
    if (phase_ == Phase::Fault) return;
    if (phase_ == Phase::Drain) {
      if (uint32_t(now - since_) >= settings_.drainTimeoutMs) {
        phase_ = Phase::Fault; // No terminal reply: synchronization is unproven.
        parser_.reset();
      }
      return;
    }
    if (active_ && phase_ != Phase::Submission && phase_ != Phase::Prompt &&
        uint32_t(now - activeEvent_.occurredAtMs) >= SMS_EVENT_MAX_AGE_MS)
      finishPending(SmsOutcome::EXPIRED, now);
    if (phase_ == Phase::Backoff) {
      if (uint32_t(now - since_) < settings_.pollDelayMs) return;
      advance(resume_);
    }
    if (waiting_) {
      const uint32_t timeout = phase_ == Phase::Prompt ? settings_.promptTimeoutMs :
          phase_ == Phase::Submission ? settings_.submitTimeoutMs : settings_.commandTimeoutMs;
      if (uint32_t(now - since_) < timeout) return;
      if (phase_ == Phase::Prompt) {
        io.writeByte(0x1B);  // Cancel a prompt that may have arrived late.
        rejectActive(now, false);
        drain(now);
      } else if (phase_ == Phase::Submission) {
        finish(target_, SmsOutcome::AMBIGUOUS, now); // Ctrl-Z was already sent.
        drain(now);
      } else drain(now); // A late command OK must not acknowledge a later command.
      return;
    }
    switch (phase_) {
      case Phase::Probe: send(io, "AT\r", now); break;
      case Phase::Echo: send(io, "ATE0\r", now); break;
      case Phase::Sim: simReady_ = false; send(io, "AT+CPIN?\r", now); break;
      case Phase::Registration:
        registered_ = false; send(io, "AT+CREG?\r", now); break;
      case Phase::TextMode: send(io, "AT+CMGF=1\r", now); break;
      case Phase::Ready:
        if (awaitingFresh_ || !hasLive_) return;
        if (uint32_t(now - lastRegistrationAt_) >= settings_.registrationCheckMs) {
          advance(Phase::Registration); return;
        }
        if (!active_) {
          if (!takeNextSmsEvent(outbox_, now, activeEvent_)) return;
          active_ = true;
          for (auto& r : recipients_) { r.attempts = 0; r.lastAttemptAt = 0; }
          lastOutcome_ = SmsOutcome::NOT_ATTEMPTED;
        }
        if (activeEvent_.state != live_ || activeEvent_.episode != episode_) {
          finishPending(SmsOutcome::DEFERRED, now); return;
        }
        // All eligible first attempts precede retries of this logical event.
        for (uint8_t pass = 0; pass < 2; ++pass) {
          for (uint8_t slot = 0; slot < 2; ++slot) {
            auto& r = recipients_[slot];
            if (!(activeEvent_.recipients & slotBit(slot))) continue;
            if (r.attempts >= 2) { finish(slot, SmsOutcome::REJECTED, now); continue; }
            if ((pass == 0) != (r.attempts == 0)) continue;
            if (r.attempts && uint32_t(now - r.lastAttemptAt) < settings_.retryDelayMs) continue;
            target_ = slot;
            sendCmgs(io, now);
            return;
          }
        }
        break;
      default: break;
    }
  }

 private:
  struct Recipient {
    char number[17] = {}; // Canonical form: optional + is removed, digits retained.
    uint8_t attempts = 0, attemptNumber = 0;
    uint32_t lastAttemptAt = 0, totalAttempts = 0, attemptId = 0;
    SmsOutcome outcome = SmsOutcome::NOT_ATTEMPTED;
    uint32_t outcomeId = 0, outcomeEpisode = 0;
    uint32_t submittedEpisode = 0, submittedAt = 0;
    TempState submittedState = TempState::Normal;
    uint32_t ambiguousEpisode = 0, ambiguousAt = 0;
    SmsEventKind ambiguousKind = SmsEventKind::None;
    TempState ambiguousState = TempState::Normal;
    uint32_t rejectedEpisode = 0, rejectedAt = 0;
    TempState rejectedState = TempState::Normal;
  };
  static uint8_t slotBit(uint8_t slot) { return uint8_t(1U << slot); }
  void configure(uint8_t slot, const char* value) {
    if (!validRecipient(value)) return;
    if (*value == '+') ++value;
    snprintf(recipients_[slot].number, sizeof recipients_[slot].number, "%s", value);
  }
  uint8_t enabledMask() const {
    return uint8_t((recipientEnabled(0) ? 1 : 0) | (recipientEnabled(1) ? 2 : 0));
  }
  uint8_t recoveryMask() const {
    uint8_t mask = 0;
    for (uint8_t slot = 0; slot < 2; ++slot) {
      const auto& r = recipients_[slot];
      if (recipientEnabled(slot) && r.submittedEpisode == episode_ &&
          r.submittedState != TempState::Normal &&
          !(r.ambiguousKind == SmsEventKind::Recovery && r.ambiguousEpisode == episode_))
        mask |= slotBit(slot);
    }
    return mask;
  }
  bool hasEquivalent(TempState state, uint8_t slot) const {
    if (active_ && activeEvent_.state == state && activeEvent_.episode == episode_ &&
        (activeEvent_.recipients & slotBit(slot))) return true;
    for (uint8_t i = 0; i < outbox_.count; ++i)
      if (outbox_.entries[i].state == state && outbox_.entries[i].episode == episode_ &&
          (outbox_.entries[i].recipients & slotBit(slot))) return true;
    return false;
  }
  uint8_t eligibleMask(SmsEventKind kind, uint32_t now, bool reconciling = false) const {
    uint8_t mask = 0;
    for (uint8_t slot = 0; slot < 2; ++slot) {
      const auto& r = recipients_[slot];
      if (!recipientEnabled(slot)) continue;
      if (live_ == TempState::Normal) {
        if (!(recoveryMask() & slotBit(slot))) continue;
      } else {
        if (r.ambiguousEpisode == episode_ && r.ambiguousState == live_ &&
            r.ambiguousKind != SmsEventKind::None && uint32_t(now - r.ambiguousAt) < 300000U) continue;
        if (reconciling && ((r.submittedEpisode == episode_ && r.submittedState == live_ &&
             uint32_t(now - r.submittedAt) < 300000U) ||
            (r.rejectedEpisode == episode_ && r.rejectedState == live_ &&
             uint32_t(now - r.rejectedAt) < 300000U))) continue;
      }
      if ((reconciling || kind == SmsEventKind::AbnormalReminder) && hasEquivalent(live_, slot)) continue;
      mask |= slotBit(slot);
    }
    return mask;
  }
  void drain(uint32_t now) {
    phase_ = Phase::Drain; waiting_ = false; since_ = now; parser_.reset();
  }
  static const char* messageBody(const SmsEvent& event) {
    switch (event.state) {
      case TempState::TooHot: return "Vaccine carrier: HIGH TEMPERATURE. Check carrier.";
      case TempState::TooCold: return "Vaccine carrier: LOW TEMPERATURE. Check carrier.";
      case TempState::SensorFault: return "Vaccine carrier: SENSOR FAULT. Check sensor.";
      case TempState::Normal: return "Vaccine carrier: temperature returned to NORMAL.";
    }
    return "Vaccine carrier: status unknown.";
  }
  void send(SmsUart& io, const char* command, uint32_t now) {
    parser_.reset();
    io.write(command, strlen(command));
    waiting_ = true;
    since_ = now;
  }
  void sendCmgs(SmsUart& io, uint32_t now) {
    char command[48];
    // Always use the canonical international form on the wire.
    const int length = snprintf(command, sizeof(command), "AT+CMGS=\"+%s\"\r", recipients_[target_].number);
    if (length <= 0 || static_cast<size_t>(length) >= sizeof(command)) {
      finish(target_, SmsOutcome::REJECTED, now); return;
    }
    auto& r = recipients_[target_];
    ++r.attempts; ++r.totalAttempts;
    r.attemptId = activeEvent_.id; r.attemptNumber = r.attempts;
    r.outcome = SmsOutcome::IN_PROGRESS; r.outcomeId = activeEvent_.id;
    r.outcomeEpisode = activeEvent_.episode;
    r.lastAttemptAt = now;
    ++totalAttempts_;
    lastAttemptEventId_ = activeEvent_.id;
    lastAttemptNumber_ = r.attempts;
    lastRecipient_ = target_;
    lastOutcome_ = SmsOutcome::IN_PROGRESS;
    lastCmsError_ = -1;
    phase_ = Phase::Prompt;
    send(io, command, now);
  }
  void advance(Phase next) {
    phase_ = next;
    waiting_ = false;
    parser_.reset();
  }
  void backoff(uint32_t now, Phase resume) {
    resume_ = resume;
    phase_ = Phase::Backoff;
    waiting_ = false;
    since_ = now;
    parser_.reset();
  }
  void rejectActive(uint32_t now, bool permanent) {
    auto& r = recipients_[target_];
    r.outcome = SmsOutcome::REJECTED; r.outcomeId = activeEvent_.id;
    r.outcomeEpisode = activeEvent_.episode;
    lastOutcome_ = SmsOutcome::REJECTED;
    lastOutcomeId_ = activeEvent_.id;
    if (permanent || r.attempts >= 2) finish(target_, SmsOutcome::REJECTED, now);
    if (permanent) {
      phase_ = Phase::Fault; // Requires operator/configuration intervention.
      waiting_ = false;
      parser_.reset();
    } else backoff(now, Phase::Probe);
  }
  void finish(uint8_t slot, SmsOutcome outcome, uint32_t now) {
    if (!active_ || !(activeEvent_.recipients & slotBit(slot))) return;
    auto& r = recipients_[slot];
    r.outcome = outcome; r.outcomeId = activeEvent_.id;
    r.outcomeEpisode = activeEvent_.episode;
    lastRecipient_ = slot;
    lastOutcome_ = outcome;
    lastOutcomeId_ = activeEvent_.id;
    if (outcome == SmsOutcome::SUBMITTED) {
      r.submittedEpisode = activeEvent_.episode;
      r.submittedState = activeEvent_.state;
      r.submittedAt = now;
      // An acknowledgement for this episode/state supersedes equivalent
      // queued events that accumulated during the active attempt.
      uint8_t keep = 0;
      for (uint8_t i = 0; i < outbox_.count; ++i) {
        const SmsEvent& queued = outbox_.entries[i];
        SmsEvent remaining = queued;
        if (queued.episode == activeEvent_.episode && queued.state == activeEvent_.state)
          remaining.recipients &= uint8_t(~slotBit(slot));
        if (!remaining.recipients) ++outbox_.droppedObsolete;
        else outbox_.entries[keep++] = remaining;
      }
      outbox_.count = keep;
    } else if (outcome == SmsOutcome::AMBIGUOUS) {
      r.ambiguousEpisode = activeEvent_.episode;
      r.ambiguousKind = activeEvent_.kind;
      r.ambiguousState = activeEvent_.state;
      r.ambiguousAt = now;
      // Remove already queued copies for this recipient/state/episode too.
      uint8_t keep = 0;
      for (uint8_t i = 0; i < outbox_.count; ++i) {
        SmsEvent queued = outbox_.entries[i];
        if (queued.episode == activeEvent_.episode && queued.state == activeEvent_.state)
          queued.recipients &= uint8_t(~slotBit(slot));
        if (queued.recipients) outbox_.entries[keep++] = queued;
        else ++outbox_.droppedObsolete;
      }
      outbox_.count = keep;
    } else if (outcome == SmsOutcome::REJECTED) {
      r.rejectedEpisode = activeEvent_.episode;
      r.rejectedState = activeEvent_.state;
      r.rejectedAt = now;
    }
    activeEvent_.recipients &= uint8_t(~slotBit(slot));
    active_ = activeEvent_.recipients != 0;
  }
  void finishPending(SmsOutcome outcome, uint32_t now) {
    for (uint8_t slot = 0; slot < 2; ++slot) finish(slot, outcome, now);
  }
  void reconcile(uint32_t now) {
    if (phase_ != Phase::Ready || awaitingFresh_ || !hasLive_) return;
    discardObsoleteSmsEvents(outbox_, live_, episode_, recoveryMask() != 0);
    const SmsEventKind kind = live_ == TempState::Normal ? SmsEventKind::Recovery : SmsEventKind::AbnormalTransition;
    const uint8_t mask = eligibleMask(kind, now, true);
    if (mask) enqueueSmsEvent(outbox_, {kind, live_, now, nextId_++, episode_, mask}, now);
  }

  Recipient recipients_[2];
  uint8_t target_ = 0, lastRecipient_ = 0;
  SmsTransportSettings settings_;
  Sim800Parser parser_;
  SmsOutbox outbox_;
  Phase phase_ = Phase::Disabled;
  Phase resume_ = Phase::Probe;
  bool waiting_ = false, simReady_ = false, registered_ = false;
  bool cmgsSeen_ = false, awaitingFresh_ = true;
  bool active_ = false, hasLive_ = false;
  TempState live_ = TempState::Normal;
  SmsEvent activeEvent_;
  uint32_t since_ = 0, lastRegistrationAt_ = 0;
  uint32_t lastSampleAt_ = 0, nextId_ = 1, episode_ = 0;
  uint32_t parserOverflows_ = 0, reconnects_ = 0, textModeFailures_ = 0;
  uint32_t lastOutcomeId_ = 0;
  uint32_t totalAttempts_ = 0, lastAttemptEventId_ = 0;
  uint8_t lastAttemptNumber_ = 0;
  int lastCmsError_ = -1;
  SmsOutcome lastOutcome_ = SmsOutcome::NOT_ATTEMPTED;
};
