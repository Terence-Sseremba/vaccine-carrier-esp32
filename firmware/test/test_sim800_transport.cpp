#include <cassert>
#include <cstdint>
#include <limits>
#include <string>
#include "sms_transport.h"

struct FakeUart : SmsUart {
  std::string sent;
  void write(const char* data, size_t length) override { sent.append(data, length); }
  void writeByte(uint8_t byte) override { sent.push_back(static_cast<char>(byte)); }
  void clear() { sent.clear(); }
};

static void feed(SmsTransport& modem, FakeUart& io, const char* reply, uint32_t now) {
  for (const char* p = reply; *p; ++p) modem.onByte(*p, now, io);
}

static void initialize(SmsTransport& modem, FakeUart& io, uint32_t now = 0,
                       TempState sample = TempState::Normal) {
  modem.tick(now, io); assert(io.sent == "AT\r"); io.clear();
  feed(modem, io, "\r\nOK\r\n", now);
  modem.tick(now, io); assert(io.sent == "ATE0\r"); io.clear();
  feed(modem, io, "ATE0\r\nOK\r\n", now);
  modem.tick(now, io); assert(io.sent == "AT+CPIN?\r"); io.clear();
  feed(modem, io, "+CPIN: READY\r\nOK\r\n", now);
  modem.tick(now, io); assert(io.sent == "AT+CREG?\r"); io.clear();
  feed(modem, io, "+CREG: 0,1\r\nOK\r\n", now);
  modem.tick(now, io); assert(io.sent == "AT+CMGF=1\r"); io.clear();
  feed(modem, io, "OK\r\n", now);
  assert(modem.phase() == SmsTransport::Phase::Ready && !modem.ready());
  modem.onSample(sample, {}, now, io);
  assert(modem.ready());
}

static void submitPrompt(SmsTransport& modem, FakeUart& io, uint32_t now) {
  modem.tick(now, io);
  assert(io.sent.find("AT+CMGS=\"+12025550123\"\r") != std::string::npos);
  io.clear();
  feed(modem, io, "\r\n> ", now);
  assert(io.sent.find("Vaccine carrier:") != std::string::npos);
  assert(!io.sent.empty() && io.sent.back() == 0x1A);
  io.clear();
}

// Reserved test destinations only. No real recipient configuration belongs here.
static void dualRecipients() {
  FakeUart io;
  SmsTransport both("+12025550123", "+12025550124");
  assert(both.recipientEnabled(0) && both.recipientEnabled(1));
  initialize(both, io);
  both.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  submitPrompt(both, io, 0);
  feed(both, io, "+CMGS: 1\r\nOK\r\n", 1);
  assert(both.recipientOutcome(0) == SmsOutcome::SUBMITTED);
  assert(both.hasActive()); // A's acceptance cannot complete B.
  both.tick(2, io);
  assert(io.sent == "AT+CMGS=\"+12025550124\"\r"); io.clear();
  feed(both, io, "> ", 2); io.clear();
  feed(both, io, "+CMGS: 2\r\nOK\r\n", 3);
  assert(both.recipientOutcome(1) == SmsOutcome::SUBMITTED && !both.hasActive());
  assert(both.recipientOutcomeId(0) == both.recipientOutcomeId(1));
  assert(both.recipientEpisode(0) == both.recipientEpisode(1));
  assert(both.totalAttempts() == 2);

  // A may have been accepted while confirmation is lost. B remains pending,
  // but a silent shared modem must fault instead of attributing late bytes to B.
  FakeUart silentIo;
  SmsTransport ambiguousA("+12025550123", "+12025550124");
  initialize(ambiguousA, silentIo);
  ambiguousA.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, silentIo);
  submitPrompt(ambiguousA, silentIo, 0);
  ambiguousA.tick(65000, silentIo);
  assert(ambiguousA.recipientOutcome(0) == SmsOutcome::AMBIGUOUS);
  assert(ambiguousA.hasActive() && ambiguousA.recipientAttempts(1) == 0);
  ambiguousA.tick(130000, silentIo);
  assert(ambiguousA.phase() == SmsTransport::Phase::Fault);
  feed(ambiguousA, silentIo, "+CMGS: 9\r\nOK\r\n", 130001);
  ambiguousA.tick(200000, silentIo);
  assert(ambiguousA.recipientOutcome(0) == SmsOutcome::AMBIGUOUS);
  assert(ambiguousA.recipientAttempts(1) == 0 && ambiguousA.hasActive());

  SmsTransport duplicate("+12025550123", "12025550123");
  assert(duplicate.recipientEnabled(0) && !duplicate.recipientEnabled(1));
  SmsTransport onlyB("", "+12025550124");
  assert(!onlyB.recipientEnabled(0) && onlyB.recipientEnabled(1));
  SmsTransport invalidA("bad\rAT", "+12025550124");
  SmsTransport invalidB("+12025550123", "bad");
  assert(!invalidA.recipientEnabled(0) && invalidA.recipientEnabled(1));
  assert(invalidB.recipientEnabled(0) && !invalidB.recipientEnabled(1));
  SmsTransport neither("bad", ""); assert(!neither.enabled());
  assert(std::string(SmsTransport::recipientLabel(0)) == "A");
  assert(std::string(SmsTransport::recipientLabel(1)) == "B");

  FakeUart routingIo;
  initialize(onlyB, routingIo);
  onlyB.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, routingIo);
  onlyB.tick(0, routingIo);
  assert(routingIo.sent == "AT+CMGS=\"+12025550124\"\r"); routingIo.clear();
  initialize(invalidA, routingIo);
  invalidA.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, routingIo);
  invalidA.tick(0, routingIo);
  assert(routingIo.sent == "AT+CMGS=\"+12025550124\"\r"); routingIo.clear();
  initialize(invalidB, routingIo);
  invalidB.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, routingIo);
  invalidB.tick(0, routingIo);
  assert(routingIo.sent == "AT+CMGS=\"+12025550123\"\r"); routingIo.clear();
}

static void dualFailuresAndFairness() {
  FakeUart io;
  SmsTransport aFails("+12025550123", "+12025550124");
  initialize(aFails, io);
  aFails.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  aFails.tick(0, io); assert(io.sent == "AT+CMGS=\"+12025550123\"\r"); io.clear();
  feed(aFails, io, "+CMS ERROR: 500\r\n", 1);
  assert(aFails.recipientAttemptNumber(0) == 1 && aFails.recipientAttempts(1) == 0);
  initialize(aFails, io, 5001, TempState::TooHot);
  aFails.tick(5001, io); // B's first attempt precedes A's retry.
  assert(io.sent == "AT+CMGS=\"+12025550124\"\r"); io.clear();
  feed(aFails, io, "> ", 5001); io.clear();
  feed(aFails, io, "+CMGS: 2\r\nOK\r\n", 5002);
  assert(aFails.recipientOutcome(1) == SmsOutcome::SUBMITTED);
  aFails.tick(29999, io); assert(io.sent.empty());
  aFails.tick(30000, io);
  assert(io.sent == "AT+CMGS=\"+12025550123\"\r"); io.clear();
  assert(aFails.recipientAttemptNumber(0) == 2 && aFails.recipientAttempts(1) == 1);
  feed(aFails, io, "+CMS ERROR: 500\r\n", 30001);
  assert(aFails.recipientOutcome(0) == SmsOutcome::REJECTED);
  assert(aFails.recipientOutcome(1) == SmsOutcome::SUBMITTED);
  assert(!aFails.hasActive());

  SmsTransport bFails("+12025550123", "+12025550124");
  initialize(bFails, io);
  bFails.onSample(TempState::TooCold,
      {SmsEventKind::AbnormalTransition, TempState::TooCold, 0}, 0, io);
  submitPrompt(bFails, io, 0);
  feed(bFails, io, "+CMGS: 3\r\nOK\r\n", 1);
  bFails.tick(2, io);
  assert(io.sent == "AT+CMGS=\"+12025550124\"\r"); io.clear();
  feed(bFails, io, "+CMS ERROR: 500\r\n", 3);
  assert(bFails.recipientOutcome(0) == SmsOutcome::SUBMITTED);
  assert(bFails.recipientAttemptNumber(1) == 1);
  initialize(bFails, io, 5003, TempState::TooCold);
  bFails.tick(30001, io); assert(io.sent.empty());
  bFails.tick(30002, io);
  assert(io.sent == "AT+CMGS=\"+12025550124\"\r"); io.clear();
  feed(bFails, io, "+CMS ERROR: 500\r\n", 30003);
  assert(bFails.recipientOutcome(0) == SmsOutcome::SUBMITTED);
  assert(bFails.recipientOutcome(1) == SmsOutcome::REJECTED);
  assert(bFails.recipientAttemptNumber(0) == 1 && bFails.recipientAttemptNumber(1) == 2);
}

static void dualAmbiguityAndRecovery() {
  FakeUart io;
  SmsTransport aAmbiguous("+12025550123", "+12025550124");
  initialize(aAmbiguous, io);
  aAmbiguous.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  submitPrompt(aAmbiguous, io, 0);
  aAmbiguous.tick(65000, io);
  assert(aAmbiguous.recipientOutcome(0) == SmsOutcome::AMBIGUOUS);
  feed(aAmbiguous, io, "+CMGS: 7\r\nOK\r\n", 65001);
  initialize(aAmbiguous, io, 70001, TempState::TooHot);
  aAmbiguous.tick(70001, io);
  assert(io.sent == "AT+CMGS=\"+12025550124\"\r"); io.clear();
  assert(aAmbiguous.recipientAttempts(0) == 1 && aAmbiguous.recipientAttempts(1) == 1);
  assert(aAmbiguous.recipientOutcome(0) == SmsOutcome::AMBIGUOUS);
  feed(aAmbiguous, io, "> ", 70001); io.clear();
  feed(aAmbiguous, io, "+CMGS: 8\r\nOK\r\n", 70002);
  assert(aAmbiguous.recipientOutcome(1) == SmsOutcome::SUBMITTED);

  SmsTransport bAmbiguous("+12025550123", "+12025550124");
  initialize(bAmbiguous, io);
  bAmbiguous.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  submitPrompt(bAmbiguous, io, 0);
  feed(bAmbiguous, io, "+CMGS: 9\r\nOK\r\n", 1);
  bAmbiguous.tick(2, io); io.clear();
  feed(bAmbiguous, io, "> ", 2); io.clear();
  bAmbiguous.tick(65002, io);
  assert(bAmbiguous.recipientOutcome(0) == SmsOutcome::SUBMITTED);
  assert(bAmbiguous.recipientOutcome(1) == SmsOutcome::AMBIGUOUS);
  feed(bAmbiguous, io, "+CMGS: 10\r\nOK\r\n", 65003);
  initialize(bAmbiguous, io, 70003, TempState::TooHot);
  bAmbiguous.tick(70003, io);
  assert(io.sent.empty() && bAmbiguous.recipientAttempts(1) == 1);
  bAmbiguous.onSample(TempState::Normal,
      {SmsEventKind::Recovery, TempState::Normal, 70004}, 70004, io);
  assert(bAmbiguous.queued() == 1); // Only A has accepted abnormal history.
  bAmbiguous.tick(70004, io);
  assert(io.sent == "AT+CMGS=\"+12025550123\"\r"); io.clear();
  feed(bAmbiguous, io, "> ", 70004); io.clear();
  bAmbiguous.tick(135004, io); // Recovery submission is now ambiguous.
  assert(bAmbiguous.recipientOutcome(0) == SmsOutcome::AMBIGUOUS);
  feed(bAmbiguous, io, "OK\r\n", 135005);
  initialize(bAmbiguous, io, 140005, TempState::Normal);
  bAmbiguous.tick(140005, io);
  assert(io.sent.empty() && bAmbiguous.queued() == 0);
  assert(bAmbiguous.recipientAttempts(0) == 2 && bAmbiguous.recipientAttempts(1) == 1);
}

int main() {
  dualRecipients();
  dualFailuresAndFairness();
  dualAmbiguityAndRecovery();
  // Recipient validation prevents AT command injection and disabled mode does
  // not accumulate events.
  assert(SmsTransport::validRecipient("+12025550123"));
  assert(!SmsTransport::validRecipient("+123\"\rAT"));
  assert(!SmsTransport::validRecipient(""));
  assert(!SmsTransport::validRecipient("1234567890123456"));
  FakeUart io;
  SmsTransport disabled("");
  disabled.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  disabled.tick(0, io);
  assert(!disabled.enabled() && disabled.queued() == 0 && io.sent.empty());

  // Partial and multiple replies, unsolicited lines, malformed registrations,
  // and oversized lines cannot produce spurious acknowledgements.
  Sim800Parser parser;
  assert(parser.feed('+').kind == AtReplyKind::None);
  assert(parser.feed('C').kind == AtReplyKind::None);
  for (char c : std::string("REG: 0,5\r\n")) {
    auto reply = parser.feed(c);
    if (c == '\n') assert(reply.kind == AtReplyKind::RegisteredRoaming);
  }
  for (char c : std::string("+CREG: nonsense\r\n")) {
    auto reply = parser.feed(c);
    if (c == '\n') assert(reply.kind == AtReplyKind::Other);
  }
  for (size_t i = 0; i < Sim800Parser::CAPACITY + 5; ++i) parser.feed('X');
  assert(parser.feed('\n').kind == AtReplyKind::Overflow);
  assert(parser.feed('>').kind == AtReplyKind::Prompt);
  parser.feed(' ');
  for (char c : std::string("+CMS ERROR: 304\r\n")) {
    auto reply = parser.feed(c);
    if (c == '\n') assert(reply.kind == AtReplyKind::CmsError && reply.code == 304);
  }
  for (char c : std::string("+CMGS: nonsense\r\n")) {
    auto reply = parser.feed(c);
    if (c == '\n') assert(reply.kind == AtReplyKind::Other);
  }
  for (char c : std::string("RING\r\nOK\r\n")) {
    auto reply = parser.feed(c);
    if (c == '\n' && reply.kind == AtReplyKind::Other) continue;
  }

  // A silent modem cannot be reused until its old command terminates.
  SmsTransport silent("+12025550123");
  silent.tick(0, io); assert(io.sent == "AT\r"); io.clear();
  silent.tick(4999, io); assert(io.sent.empty());
  silent.tick(5000, io); assert(silent.phase() == SmsTransport::Phase::Drain);
  silent.tick(9999, io); assert(io.sent.empty());
  feed(silent, io, "OK\r\n", 10000); // Old response is drained, not reused.
  silent.tick(14999, io); assert(io.sent.empty());
  silent.tick(15000, io); assert(io.sent == "AT\r"); io.clear();

  FakeUart silentIo;
  SmsTransport neverReplies("+12025550123");
  neverReplies.tick(0, silentIo); silentIo.clear();
  neverReplies.tick(5000, silentIo);
  assert(neverReplies.phase() == SmsTransport::Phase::Drain);
  neverReplies.tick(69999, silentIo);
  assert(neverReplies.phase() == SmsTransport::Phase::Drain);
  neverReplies.tick(70000, silentIo);
  assert(neverReplies.phase() == SmsTransport::Phase::Fault);
  feed(neverReplies, silentIo, "OK\r\n", 70001);
  neverReplies.tick(999999, silentIo);
  assert(neverReplies.phase() == SmsTransport::Phase::Fault && silentIo.sent.empty());

  FakeUart deadlineIo;
  SmsTransport deadlineReply("+12025550123");
  deadlineReply.tick(0, deadlineIo); deadlineIo.clear();
  deadlineReply.tick(5000, deadlineIo);
  feed(deadlineReply, deadlineIo, "OK\r\n", 70000); // UART service precedes tick.
  assert(deadlineReply.phase() == SmsTransport::Phase::Fault);
  deadlineReply.tick(75000, deadlineIo);
  assert(deadlineIo.sent.empty());

  // SIM not ready and delayed registration do not advance to SMS setup.
  SmsTransport waiting("+12025550123");
  waiting.tick(0, io); io.clear(); feed(waiting, io, "OK\r\n", 0);
  waiting.tick(0, io); io.clear(); feed(waiting, io, "OK\r\n", 0);
  waiting.tick(0, io); io.clear(); feed(waiting, io, "+CPIN: SIM PIN\r\nOK\r\n", 0);
  assert(waiting.phase() == SmsTransport::Phase::Backoff);
  waiting.tick(5000, io); assert(io.sent == "AT+CPIN?\r"); io.clear();
  feed(waiting, io, "+CPIN: READY\r\nOK\r\n", 5000);
  waiting.tick(5000, io); io.clear();
  feed(waiting, io, "+CREG: 0,2\r\nOK\r\n", 5000);
  assert(waiting.phase() == SmsTransport::Phase::Backoff);
  waiting.tick(10000, io); assert(io.sent == "AT+CREG?\r"); io.clear();
  feed(waiting, io, "+CREG: 0,5\r\nOK\r\n", 10000);
  waiting.tick(10000, io); assert(io.sent == "AT+CMGF=1\r"); io.clear();
  feed(waiting, io, "ERROR\r\n", 10000);
  assert(waiting.phase() == SmsTransport::Phase::Backoff && waiting.textModeFailures() == 1);

  // Positively acknowledged submission needs both +CMGS and final OK.
  SmsTransport success("+12025550123");
  initialize(success, io);
  success.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 10}, 10, io);
  assert(success.queued() == 1);
  submitPrompt(success, io, 10);
  feed(success, io, "+CMGS: 12\r\n", 20);
  assert(success.lastOutcome() != SmsOutcome::SUBMITTED);
  feed(success, io, "OK\r\n", 20);
  assert(success.lastOutcome() == SmsOutcome::SUBMITTED && !success.hasActive());
  assert(success.queued() == 0);
  feed(success, io, "+CREG: 0,0\r\n", 30);
  assert(success.phase() == SmsTransport::Phase::Backoff);
  success.onSample(TempState::Normal,
      {SmsEventKind::Recovery, TempState::Normal, 40}, 40, io);
  assert(success.queued() == 1);
  success.tick(5030, io); assert(io.sent == "AT+CREG?\r"); io.clear();
  feed(success, io, "+CREG: 0,1\r\nOK\r\n", 5030);
  success.tick(5030, io); assert(io.sent == "AT+CMGF=1\r"); io.clear();
  feed(success, io, "OK\r\n", 5030);
  success.onSample(TempState::Normal, {}, 5031, io);
  assert(success.queued() == 1); // Exactly one justified recovery.

  // Explicit permanent error does not retry. A transient rejection can retry
  // only after resynchronization and at least 30 seconds.
  SmsTransport permanent("+12025550123");
  initialize(permanent, io);
  permanent.onSample(TempState::SensorFault,
      {SmsEventKind::AbnormalTransition, TempState::SensorFault, 0}, 0, io);
  submitPrompt(permanent, io, 0);
  feed(permanent, io, "+CMS ERROR: 304\r\n", 1);
  assert(!permanent.hasActive() && permanent.lastOutcome() == SmsOutcome::REJECTED);
  assert(permanent.phase() == SmsTransport::Phase::Fault);
  permanent.tick(300000, io);
  assert(permanent.totalAttempts() == 1 && io.sent.empty());

  SmsTransport retry("+12025550123");
  initialize(retry, io);
  retry.onSample(TempState::TooCold,
      {SmsEventKind::AbnormalTransition, TempState::TooCold, 0}, 0, io);
  retry.tick(0, io); io.clear();
  feed(retry, io, "+CMS ERROR: 500\r\n", 1);
  assert(retry.hasActive() && retry.activeAttempts() == 1);
  retry.tick(5001, io); io.clear(); feed(retry, io, "OK\r\n", 5001);
  retry.tick(5001, io); io.clear(); feed(retry, io, "OK\r\n", 5001);
  retry.tick(5001, io); io.clear(); feed(retry, io, "+CPIN: READY\r\nOK\r\n", 5001);
  retry.tick(5001, io); io.clear(); feed(retry, io, "+CREG: 0,1\r\nOK\r\n", 5001);
  retry.tick(5001, io); io.clear(); feed(retry, io, "OK\r\n", 5001);
  retry.onSample(TempState::TooCold, {}, 5001, io);
  retry.tick(29999, io); assert(io.sent.empty());
  retry.tick(30000, io); assert(retry.activeAttempts() == 2); io.clear();
  feed(retry, io, "ERROR\r\n", 30001);
  assert(!retry.hasActive() && retry.lastOutcome() == SmsOutcome::REJECTED);

  // CMS 331 means network unavailable. Reprobe at bounded intervals, wait for
  // registration, then make only the second eligible attempt after 30 seconds.
  FakeUart networkIo;
  SmsTransport network("+12025550123");
  initialize(network, networkIo);
  network.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, networkIo);
  submitPrompt(network, networkIo, 0);
  feed(network, networkIo, "+CMS ERROR: 331\r\n", 1);
  assert(network.phase() == SmsTransport::Phase::Backoff);
  assert(network.hasActive() && network.activeAttempts() == 1);
  network.tick(5000, networkIo); assert(networkIo.sent.empty());
  network.tick(5001, networkIo); assert(networkIo.sent == "AT\r"); networkIo.clear();
  feed(network, networkIo, "OK\r\n", 5001);
  network.tick(5001, networkIo); assert(networkIo.sent == "ATE0\r"); networkIo.clear();
  feed(network, networkIo, "OK\r\n", 5001);
  network.tick(5001, networkIo); assert(networkIo.sent == "AT+CPIN?\r"); networkIo.clear();
  feed(network, networkIo, "+CPIN: READY\r\nOK\r\n", 5001);
  network.tick(5001, networkIo); assert(networkIo.sent == "AT+CREG?\r"); networkIo.clear();
  feed(network, networkIo, "+CREG: 0,2\r\nOK\r\n", 5001);
  assert(network.phase() == SmsTransport::Phase::Backoff);
  network.tick(10000, networkIo); assert(networkIo.sent.empty());
  network.tick(10001, networkIo); assert(networkIo.sent == "AT+CREG?\r"); networkIo.clear();
  feed(network, networkIo, "+CREG: 0,1\r\nOK\r\n", 10001);
  network.tick(10001, networkIo); assert(networkIo.sent == "AT+CMGF=1\r"); networkIo.clear();
  feed(network, networkIo, "OK\r\n", 10001);
  network.onSample(TempState::TooHot, {}, 10002, networkIo);
  network.tick(29999, networkIo); assert(networkIo.sent.empty());
  submitPrompt(network, networkIo, 30000);
  assert(network.activeAttempts() == 2);
  feed(network, networkIo, "+CMGS: 9\r\nOK\r\n", 30001);
  assert(network.lastOutcome() == SmsOutcome::SUBMITTED && !network.hasActive());
  network.tick(30002, networkIo);
  assert(network.totalAttempts() == 2 && networkIo.sent.empty());

  // A pre-payload prompt timeout is cancelled and eligible for bounded retry.
  SmsTransport promptTimeout("+12025550123");
  initialize(promptTimeout, io);
  promptTimeout.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  promptTimeout.tick(0, io); io.clear();
  promptTimeout.tick(10000, io);
  assert(promptTimeout.hasActive() && promptTimeout.activeAttempts() == 1);
  assert(io.sent == std::string(1, 0x1B)); io.clear();

  // A post-payload timeout is ambiguous and is never resent as that event.
  SmsTransport ambiguous("+12025550123");
  initialize(ambiguous, io);
  ambiguous.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  submitPrompt(ambiguous, io, 0);
  ambiguous.tick(64999, io); assert(ambiguous.hasActive());
  ambiguous.tick(65000, io);
  assert(!ambiguous.hasActive() && ambiguous.lastOutcome() == SmsOutcome::AMBIGUOUS);
  assert(ambiguous.queued() == 0);
  feed(ambiguous, io, "+CMGS: 99\r\nOK\r\n", 65000);
  assert(ambiguous.lastOutcome() == SmsOutcome::AMBIGUOUS);
  initialize(ambiguous, io, 70000, TempState::TooHot);
  assert(ambiguous.queued() == 0); // No immediate duplicate after ambiguous result.

  // A recovery payload may have been accepted even when its final response is
  // lost. Reconnection must not synthesize another recovery for that episode.
  FakeUart recoveryIo;
  SmsTransport recovery("+12025550123");
  initialize(recovery, recoveryIo);
  recovery.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, recoveryIo);
  submitPrompt(recovery, recoveryIo, 0);
  feed(recovery, recoveryIo, "+CMGS: 10\r\nOK\r\n", 1);
  assert(recovery.lastOutcome() == SmsOutcome::SUBMITTED);
  recovery.onSample(TempState::Normal,
      {SmsEventKind::Recovery, TempState::Normal, 2}, 2, recoveryIo);
  submitPrompt(recovery, recoveryIo, 2);
  recovery.tick(65002, recoveryIo);
  assert(recovery.lastOutcome() == SmsOutcome::AMBIGUOUS);
  assert(!recovery.hasActive() && recovery.queued() == 0);
  const uint32_t attemptsBeforeReconnect = recovery.totalAttempts();
  feed(recovery, recoveryIo, "OK\r\n", 65002);
  initialize(recovery, recoveryIo, 70002, TempState::Normal);
  recovery.tick(70003, recoveryIo);
  assert(recovery.lastOutcome() == SmsOutcome::AMBIGUOUS);
  assert(recovery.queued() == 0 && recoveryIo.sent.empty());
  assert(recovery.totalAttempts() == attemptsBeforeReconnect);
  recovery.onSample(TempState::Normal, {}, 72000, recoveryIo);
  assert(recovery.queued() == 0);

  // A distinct abnormal episode retains its own legitimate recovery event.
  recovery.onSample(TempState::TooCold,
      {SmsEventKind::AbnormalTransition, TempState::TooCold, 73000}, 73000, recoveryIo);
  submitPrompt(recovery, recoveryIo, 73000);
  feed(recovery, recoveryIo, "+CMGS: 11\r\nOK\r\n", 73001);
  recovery.onSample(TempState::Normal,
      {SmsEventKind::Recovery, TempState::Normal, 73002}, 73002, recoveryIo);
  assert(recovery.queued() == 1);
  submitPrompt(recovery, recoveryIo, 73002);
  feed(recovery, recoveryIo, "+CMGS: 12\r\nOK\r\n", 73003);
  assert(recovery.lastOutcome() == SmsOutcome::SUBMITTED && recovery.queued() == 0);

  // A live state change before payload cancels the old request. A change after
  // payload waits for its outcome, then queues only a justified recovery.
  SmsTransport beforePayload("+12025550123");
  initialize(beforePayload, io);
  beforePayload.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  beforePayload.tick(0, io); io.clear();
  beforePayload.onSample(TempState::TooCold,
      {SmsEventKind::AbnormalTransition, TempState::TooCold, 1}, 1, io);
  assert(io.sent == std::string(1, 0x1B)); io.clear();
  assert(!beforePayload.hasActive() && beforePayload.queued() == 1);
  assert(beforePayload.lastOutcome() == SmsOutcome::DEFERRED);

  SmsTransport afterPayload("+12025550123");
  initialize(afterPayload, io);
  afterPayload.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  submitPrompt(afterPayload, io, 0);
  afterPayload.onSample(TempState::Normal,
      {SmsEventKind::Recovery, TempState::Normal, 1}, 1, io);
  assert(afterPayload.hasActive() && afterPayload.queued() == 0);
  feed(afterPayload, io, "+CMGS: 7\r\nOK\r\n", 2);
  assert(afterPayload.lastOutcome() == SmsOutcome::SUBMITTED);
  assert(afterPayload.queued() == 1); // One recovery, not the stale hot warning.
  afterPayload.onSample(TempState::Normal, {}, 3, io);
  assert(afterPayload.queued() == 1);

  SmsTransport sameAgain("+12025550123");
  initialize(sameAgain, io);
  sameAgain.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  submitPrompt(sameAgain, io, 0);
  sameAgain.onSample(TempState::TooCold,
      {SmsEventKind::AbnormalTransition, TempState::TooCold, 1}, 1, io);
  sameAgain.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 2}, 2, io);
  assert(sameAgain.queued() == 1);
  feed(sameAgain, io, "+CMGS: 8\r\nOK\r\n", 3);
  assert(sameAgain.queued() == 0); // Active acknowledgement covers current state.

  // Reconnection with an expired historical event generates a current-state
  // event for each abnormal category after a fresh sample.
  for (TempState state : {TempState::TooHot, TempState::TooCold,
                          TempState::SensorFault}) {
    FakeUart local;
    SmsTransport recovered("+12025550123");
    recovered.onSample(state, {SmsEventKind::AbnormalTransition, state, 0}, 0, local);
    initialize(recovered, local, SMS_EVENT_MAX_AGE_MS, state);
    assert(recovered.droppedStale() == 1);
    assert(recovered.queued() == 1);
    recovered.onSample(state, {}, SMS_EVENT_MAX_AGE_MS + 1, local);
    assert(recovered.queued() == 1);
    recovered.onSample(state, {}, SMS_EVENT_MAX_AGE_MS + 2, local);
    assert(recovered.queued() == 1);
  }

  // The policy keeps monitoring and producing events while GSM is absent.
  SmsTransport offline("+12025550123");
  SmsPolicyTracker policy;
  FakeUart offlineIo;
  for (uint32_t i = 0; i < 4; ++i) {
    const TempState state = i & 1 ? TempState::TooCold : TempState::TooHot;
    const SmsEvent event = updateSmsPolicy(policy, state, i * 2000U, 300000U);
    offline.onSample(state, event, i * 2000U, offlineIo);
    offline.tick(i * 2000U, offlineIo);
    assert(event.kind == SmsEventKind::AbnormalTransition);
  }
  assert(offline.queued() == 1); // Current state, not four stale warnings.
  offline.onSample(TempState::TooCold,
      {SmsEventKind::AbnormalReminder, TempState::TooCold, 300000}, 300000, offlineIo);
  assert(offline.queued() == 1); // Reminder coalesces with pending same state.

  // VC-004 queue bounds, expiry, 32-bit rollover, and live-state suppression.
  SmsOutbox queue;
  for (uint32_t i = 0; i <= SMS_QUEUE_CAPACITY; ++i)
    enqueueSmsEvent(queue, {SmsEventKind::AbnormalReminder, TempState::TooHot, i}, i);
  assert(queue.count == 8 && queue.droppedFull == 1);
  discardStaleSmsEvents(queue, SMS_EVENT_MAX_AGE_MS + 20);
  assert(queue.count == 0 && queue.droppedStale == 8);
  SmsTransport wrap("+12025550123"); FakeUart wrapIo;
  const uint32_t nearWrap = std::numeric_limits<uint32_t>::max() - 100U;
  wrap.tick(nearWrap, wrapIo); wrapIo.clear();
  wrap.tick(4898U, wrapIo); assert(wrapIo.sent.empty());
  wrap.tick(4899U, wrapIo); assert(wrap.phase() == SmsTransport::Phase::Drain);

  SmsTransport stale("+12025550123");
  stale.onSample(TempState::TooHot,
      {SmsEventKind::AbnormalTransition, TempState::TooHot, 0}, 0, io);
  stale.onSample(TempState::Normal,
      {SmsEventKind::Recovery, TempState::Normal, 1}, 1, io);
  assert(stale.queued() == 0); // No previously submitted abnormal episode.
  return 0;
}
