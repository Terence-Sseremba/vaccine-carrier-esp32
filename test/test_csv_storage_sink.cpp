#include "csv_storage_sink.h"
#include "logging_coordinator.h"
#include "fake_file_storage.h"

#include <cassert>
#include <string>

using namespace logging;
using Op = FakeFileStorage::Op;

static std::string csv(const Record& r) {
  char bytes[512]; size_t needed = 0;
  assert(formatCsv(r, bytes, sizeof bytes, needed) == FormatResult::Ok);
  return std::string(bytes, needed - 1);
}
static void faultNext(FakeFileStorage& f, Op op, FileResult result,
                      size_t bytes = static_cast<size_t>(-1), bool discard = false) {
  f.inject(op, f.calls[op] + 1, result, bytes, discard);
}
static void complete(CsvStorageSink& sink, const Record& r, unsigned limit = 200) {
  for (unsigned i = 0; i < limit; ++i) {
    const auto result = sink.write(r);
    if (result == WriteResult::Accepted) return;
    assert(result == WriteResult::Failed && sink.lastError() == StorageError::Budget);
  }
  assert(false && "scan failed to complete within test limit");
}
struct FakeClock : StorageClock {
  mutable uint64_t tick = 0;
  uint64_t micros() const override { tick += 7; return tick; }
};

static void normalAndBudget() {
  FakeFileStorage f; FakeClock clock;
  CsvStorageSink s(f, 17, &clock); Factory factory("boot-a");
  Record t1, t2, e;
  assert(factory.temperature(t1, 1, 4.25f, Status::Normal, true));
  assert(factory.event(e, 2, Event::SmsFailed, "a,\"b\"\r\nc\nd"));
  assert(factory.temperature(t2, 3, 5.5f, Status::Normal, true));
  complete(s, t1); complete(s, e); complete(s, t2);
  assert(f.bytes("temperature.csv") == std::string(TEMPERATURE_HEADER) + csv(t1) + csv(t2));
  assert(f.bytes("events.csv") == std::string(EVENT_HEADER) + csv(e));
  assert(s.lastLatencyMicros() == 7 && s.recoveries() > 0); // Budget had retained a head.
  assert(s.destination() == std::string("temperature.csv"));
  // Reopen with fresh scan state, including a record spanning physical lines.
  CsvStorageSink reopened(f, 31);
  assert(reopened.write(t2) == WriteResult::Failed && reopened.lastError() == StorageError::Budget);
  complete(reopened, t2);
  complete(reopened, e);
  assert(f.bytes("events.csv") == std::string(EVENT_HEADER) + csv(e));
}

static void failuresAndRetry() {
  Factory factory("faults"); Record t, e;
  assert(factory.temperature(t, 0, 4, Status::Normal, true));
  assert(factory.event(e, 1, Event::Boot));
  FakeFileStorage f; f.available = false; CsvStorageSink s(f);
  assert(s.write(t) == WriteResult::Unavailable);
  assert(s.lastOperation() == StorageOperation::Open && s.lastError() == StorageError::Unavailable);
  f.available = true;
  faultNext(f, Op::Open, FileResult::Failed);
  assert(s.write(t) == WriteResult::Failed && s.lastOperation() == StorageOperation::Open);
  complete(s, t);
  assert(s.recoveries() == 1);
  faultNext(f, Op::Open, FileResult::Failed);
  assert(s.write(e) == WriteResult::Failed && s.destination() == std::string("events.csv"));
  complete(s, e);

  Record next; assert(factory.temperature(next, 2, 5, Status::Normal, true));
  faultNext(f, Op::Append, FileResult::Ok, 0);
  assert(s.write(next) == WriteResult::Failed && s.lastError() == StorageError::ShortWrite);
  assert(s.shortWrites() == 1 && f.bytes("temperature.csv") == std::string(TEMPERATURE_HEADER) + csv(t));
  complete(s, next);
  Record third; assert(factory.temperature(third, 3, 6, Status::Normal, true));
  faultNext(f, Op::Append, FileResult::Ok, 7);
  assert(s.write(third) == WriteResult::Failed && s.shortWrites() == 2);
  assert(f.bytes("temperature.csv").substr(f.bytes("temperature.csv").size() - 7) == csv(third).substr(0, 7));
  const auto partialThird = f.bytes("temperature.csv");
  assert(s.write(third) == WriteResult::Failed && s.lastError() == StorageError::AmbiguousTail);
  assert(f.bytes("temperature.csv") == partialThird && s.repairs() == 0);
  // Explicit operator repair in the fake; the adapter never guesses ownership.
  f.setFile("temperature.csv", std::string(TEMPERATURE_HEADER) + csv(t) + csv(next));
  complete(s, third);
  assert(s.repairs() == 0);
  assert(f.bytes("temperature.csv") == std::string(TEMPERATURE_HEADER) + csv(t) + csv(next) + csv(third));

  Record fourth; assert(factory.temperature(fourth, 4, 7, Status::Normal, true));
  faultNext(f, Op::Flush, FileResult::Failed, static_cast<size_t>(-1), true);
  assert(s.write(fourth) == WriteResult::Failed && s.lastOperation() == StorageOperation::Flush);
  assert(f.bytes("temperature.csv") == std::string(TEMPERATURE_HEADER) + csv(t) + csv(next) + csv(third));
  complete(s, fourth);
  Record fifth; assert(factory.temperature(fifth, 5, 8, Status::Normal, true));
  faultNext(f, Op::Flush, FileResult::Failed);
  assert(s.write(fifth) == WriteResult::Failed);
  const auto existing = f.bytes("temperature.csv");
  assert(existing.substr(existing.size() - csv(fifth).size()) == csv(fifth));
  assert(s.write(fifth) == WriteResult::Accepted);
  assert(f.bytes("temperature.csv") == existing); // No duplicate append.

  faultNext(f, Op::Read, FileResult::Failed);
  CsvStorageSink fresh(f);
  assert(fresh.write(fifth) == WriteResult::Failed && fresh.lastOperation() == StorageOperation::Read);
  assert(fresh.write(fifth) == WriteResult::Accepted);
}

static void disconnectAndRepair() {
  Factory factory("reconnect"); Record t, e;
  assert(factory.temperature(t, 0, 4, Status::Normal, true));
  assert(factory.event(e, 1, Event::Boot));
  FakeFileStorage f; CsvStorageSink s(f);
  faultNext(f, Op::Open, FileResult::Unavailable);
  assert(s.write(t) == WriteResult::Unavailable);
  faultNext(f, Op::Append, FileResult::Unavailable);
  assert(s.write(t) == WriteResult::Unavailable);
  faultNext(f, Op::Flush, FileResult::Unavailable);
  assert(s.write(e) == WriteResult::Unavailable);
  complete(s, e); complete(s, t);
  Record next; assert(factory.temperature(next, 2, 5, Status::Normal, true));
  const std::string base = f.bytes("temperature.csv");
  for (size_t length : {size_t(1), size_t(9), csv(next).size() - 3}) {
    const auto original = base + csv(next).substr(0, length);
    f.setFile("temperature.csv", original);
    CsvStorageSink restarted(f);
    assert(restarted.write(next) == WriteResult::Failed);
    assert(restarted.lastError() == StorageError::AmbiguousTail);
    assert(f.bytes("temperature.csv") == original);
    assert(f.calls[Op::Truncate] == 0);
  }
}

static void invalidFiles() {
  Factory factory("integrity"); Record e;
  assert(factory.event(e, 0, Event::Boot, "a,\"b\"\r\nc"));
  const std::string row = csv(e);
  FakeFileStorage f; CsvStorageSink s(f);
  f.setFile("events.csv", std::string(EVENT_HEADER).substr(0, 8));
  assert(s.write(e) == WriteResult::Failed && s.lastError() == StorageError::HeaderMismatch);
  f.setFile("events.csv", "wrong,header\r\n");
  assert(s.write(e) == WriteResult::Failed && s.lastError() == StorageError::HeaderMismatch);
  f.setFile("events.csv", std::string(EVENT_HEADER) + "\"broken\",1,0,BOOT,\"unclosed\r\n" + row);
  const auto malformed = f.bytes("events.csv");
  assert(s.write(e) == WriteResult::Failed);
  assert(s.lastError() == StorageError::AmbiguousTail || s.lastError() == StorageError::InvalidCsv);
  assert(f.bytes("events.csv") == malformed); // No repair of ambiguous content.
  f.setFile("events.csv", std::string(EVENT_HEADER) + "\"broken\",x,0,BOOT,\"bad\"\r\n" + row);
  CsvStorageSink interior(f);
  assert(interior.write(e) == WriteResult::Failed && interior.lastError() == StorageError::InvalidCsv);
  assert(f.bytes("events.csv") == std::string(EVENT_HEADER) + "\"broken\",x,0,BOOT,\"bad\"\r\n" + row);

  // A valid final record without CRLF is retained and separated before append.
  Factory other("other"); Record next;
  assert(other.event(next, 1, Event::SmsAttempt, "next"));
  f.setFile("events.csv", std::string(EVENT_HEADER) + row.substr(0, row.size() - 2));
  CsvStorageSink noNewline(f);
  complete(noNewline, next);
  assert(f.bytes("events.csv") == std::string(EVENT_HEADER) + row + csv(next));
  f.setFile("events.csv", std::string(EVENT_HEADER) + row.substr(0, row.size() - 2));
  CsvStorageSink samePending(f);
  complete(samePending, e); // Complete the terminator without duplicating the row.
  assert(f.bytes("events.csv") == std::string(EVENT_HEADER) + row);
  // A different incomplete row cannot be attributed to the pending record.
  f.setFile("events.csv", std::string(EVENT_HEADER) + row.substr(0, 5));
  CsvStorageSink ambiguous(f);
  assert(ambiguous.write(next) == WriteResult::Failed && ambiguous.lastError() == StorageError::AmbiguousTail);
  assert(f.bytes("events.csv") == std::string(EVENT_HEADER) + row.substr(0, 5));
}

static void queueIntegration() {
  FakeFileStorage f; CsvStorageSink s(f);
  Coordinator<> c; assert(c.begin("queue", 0));
  const AlertDecision quiet{false, false, false};
  c.sample(4, TempState::Normal, quiet, {}, 0);
  f.available = false;
  assert(c.service(s, 0) && c.queued() == 3 && c.front()->event == Event::Boot);
  assert(c.health() == Health::Unavailable);
  assert(!c.service(s, 999));
  f.available = true;
  assert(c.service(s, 1000));
  for (uint32_t now = 2000; c.queued() && now < 20000; now += 1000) c.service(s, now);
  assert(c.queued() == 0 && c.health() == Health::Healthy);
  assert(c.dropped() == 0 && c.accepted() == 4); // BOOT, routine, failure, recovery.
  assert(c.healthText() == std::string("ACCEPTING"));

  // The existing queue owns overflow policy; the adapter adds no buffer.
  Factory factory("pressure"); Record boot, sample, high, low;
  assert(factory.event(boot, 0, Event::Boot));
  assert(factory.temperature(sample, 1, 4, Status::Normal, true));
  assert(factory.event(high, 2, Event::TemperatureHigh));
  assert(factory.event(low, 3, Event::TemperatureLow));
  Queue<3> queue;
  assert(queue.push(boot) && queue.push(sample) && queue.push(high));
  f.available = false;
  assert(queue.service(s) == WriteResult::Unavailable && queue.front()->sequence == boot.sequence);
  assert(queue.push(low) && queue.dropped() == 1); // Evicts routine sample.
  assert(!queue.push(sample) && queue.dropped() == 2); // All important.
  f.available = true;
  while (queue.size()) {
    const auto result = queue.service(s);
    assert(result == WriteResult::Accepted || (result == WriteResult::Failed && s.lastError() == StorageError::Budget));
  }
  assert(queue.health() == Health::Healthy);
  assert(queue.size() == 0 && queue.dropped() == 2);
  const auto& eventBytes = f.bytes("events.csv");
  const auto highAt = eventBytes.find("TEMPERATURE_HIGH");
  const auto lowAt = eventBytes.find("TEMPERATURE_LOW");
  assert(highAt != std::string::npos && lowAt != std::string::npos && highAt < lowAt);

  // Formatter rejection remains a coordinator failure and never reaches storage.
  Coordinator<> bad; FakeFileStorage untouched; CsvStorageSink bs(untouched);
  assert(bad.begin("bad", 0));
  bad.sample(1000001.0f, TempState::TooHot, quiet, {}, 0);
  assert(bad.service(bs, 0));
  assert(bad.service(bs, 1000));
  const auto attempts = untouched.calls[Op::Open];
  assert(!bad.service(bs, 2000) && bad.formatFailures() == 1);
  assert(untouched.calls[Op::Open] == attempts && bad.queued() > 0);
  Record malformedRecord = boot;
  malformedRecord.bootId[0] = 0;
  assert(bs.write(malformedRecord) == WriteResult::Failed && bs.lastError() == StorageError::Format);
  assert(untouched.calls[Op::Open] == attempts);
}

static void continuityAndBoundaries() {
  Factory factory("continuity"); Record r;
  assert(factory.event(r, 0, Event::Boot, "test"));
  FakeFileStorage f;
  const auto good = std::string(EVENT_HEADER) + csv(r);
  f.setFile("events.csv", good);
  CsvStorageSink s(f, 8);
  assert(s.write(r) == WriteResult::Failed && s.lastError() == StorageError::Budget);
  auto bad = good; bad[0] = 'X';
  f.setFile("events.csv", bad); // Same size between scan opportunities.
  assert(s.write(r) == WriteResult::Failed && s.lastError() == StorageError::HeaderMismatch);
  assert(f.bytes("events.csv") == bad);
  f.setFile("events.csv", good);
  complete(s, r);
  f.setFile("events.csv", bad); // Same size after an earlier acceptance.
  assert(s.write(r) == WriteResult::Failed && s.lastError() == StorageError::HeaderMismatch);

  struct Changing : FakeFileStorage {
    unsigned checks = 0;
    unsigned changeAt = 0;
    logging::FileResult generation(uint64_t& token) override {
      if (++checks == changeAt) {
        auto bytes = files.at(active); bytes[0] = 'X'; setFile(active, bytes);
      }
      return FakeFileStorage::generation(token);
    }
  };
  for (unsigned check : {2U, 3U}) {
    Changing changing; changing.setFile("events.csv", good);
    changing.changeAt = check; // After read or between validation and append.
    CsvStorageSink cs(changing);
    assert(cs.write(r) == WriteResult::Failed && cs.lastError() == StorageError::Continuity);
    assert(changing.calls[Op::Append] == 0);
  }
  // Synthetic 4 GiB file: no allocation, first read is positive and budget bounded.
  struct Large : FakeFileStorage {
    size_t requested = 0;
    logging::FileResult size(uint64_t& bytes) override { bytes = UINT64_C(1) << 32; return FileResult::Ok; }
    logging::FileResult readAt(uint64_t, char* out, size_t length, size_t& got) override {
      requested = length; got = length;
      std::memcpy(out, EVENT_HEADER, length); return FileResult::Ok;
    }
  } large;
  CsvStorageSink ls(large, 7);
  assert(ls.write(r) == WriteResult::Failed && ls.lastError() == StorageError::Budget);
  assert(large.requested == 7);
  struct ZeroRead : FakeFileStorage {
    logging::FileResult readAt(uint64_t, char*, size_t, size_t& got) override {
      got = 0; return FileResult::Ok;
    }
  } zero;
  zero.setFile("events.csv", good);
  CsvStorageSink zs(zero);
  assert(zs.write(r) == WriteResult::Failed && zs.lastOperation() == StorageOperation::Read);
  // Separator accepts only CR: retain bytes and fail closed on retry.
  FakeFileStorage sep;
  const auto bare = good.substr(0, good.size() - 2);
  sep.setFile("events.csv", bare);
  CsvStorageSink ss(sep);
  faultNext(sep, Op::Append, FileResult::Ok, 1);
  assert(ss.write(r) == WriteResult::Failed && ss.lastError() == StorageError::ShortWrite);
  assert(sep.bytes("events.csv") == bare + "\r");
  assert(ss.write(r) == WriteResult::Failed && ss.lastError() == StorageError::AmbiguousTail);
  assert(sep.bytes("events.csv") == bare + "\r" && sep.calls[Op::Truncate] == 0);
}

int main() {
  continuityAndBoundaries();
  normalAndBudget();
  failuresAndRetry();
  disconnectAndRepair();
  invalidFiles();
  queueIntegration();
}
