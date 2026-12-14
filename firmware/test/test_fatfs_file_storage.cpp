#include "fake_fatfs_io.h"
#include "csv_storage_sink.h"
#include "logging_coordinator.h"
#include <iostream>
#include <limits>

using namespace logging;
using Op = FakeFatFsIo::Op;
using Result = FatFsResult;
static constexpr FatFsLimits limits{UINT32_MAX}; // Test policy, not production approval.
static uint64_t token(FileStorage& file) {
  uint64_t value = 0; assert(file.generation(value) == FileResult::Ok && value); return value;
}
static std::string csv(const Record& record) {
  char row[512]; size_t required = 0;
  assert(formatCsv(record, row, sizeof row, required) == FormatResult::Ok);
  return std::string(row, required - 1);
}
static WriteResult complete(CsvStorageSink& sink, const Record& record) {
  for (unsigned i = 0; i < 400; ++i) {
    const auto r = sink.write(record);
    if (r != WriteResult::InProgress) return r;
  }
  assert(false && "bounded scan did not complete"); return WriteResult::Failed;
}
static void ownershipAndFinalization() {
  FakeFatFsIo io; io.files["events.csv"] = "keep";
  FatFsSession session(io); FatFsFileStorage a(session, limits), b(session, limits);
  assert(a.open("events.csv") == FileResult::Ok && io.active.empty());
  const auto before = io.calls[Op::Open];
  assert(b.open("temperature.csv") == FileResult::Failed);
  b.close(); b.close(); assert(io.calls[Op::Open] == before);
  char bytes[4]; size_t count = 0;
  assert(a.readAt(0, bytes, 4, count) == FileResult::Ok && std::string(bytes, count) == "keep");
  const auto id = token(a);
  assert(a.flush() == FileResult::Ok && token(a) == id);
  const auto closes = io.calls[Op::Finalize];
  a.close(); a.close(); assert(io.calls[Op::Finalize] == closes);
  assert(b.open("events.csv") == FileResult::Ok && token(b) == id);
  assert(io.files.at("events.csv") == "keep"); b.close();
  assert(a.open("temperature.csv") == FileResult::Ok && io.files.at("temperature.csv").empty());
  FatFsSession duplicate(io); FatFsFileStorage denied(duplicate, limits);
  assert(duplicate.poisoned() && denied.open("events.csv") == FileResult::Failed);
  assert(token(a));
  assert(a.open("../events.csv") == FileResult::Failed); // Does not lose existing lease.
  assert(a.truncate(0) == FileResult::Failed && !session.poisoned());
}
static void boundsAndGeneration() {
  FakeFatFsIo io; io.offsetLimit = 8; io.transferLimit = 4;
  io.files["events.csv"] = "abc";
  FatFsSession session(io); FatFsFileStorage file(session, {5});
  assert(file.open("events.csv") == FileResult::Ok);
  const auto original = token(file); size_t count = 99;
  assert(file.append("de", 2, count) == FileResult::Ok && count == 2 && token(file) != original);
  const auto changed = token(file);
  assert(file.append("f", 1, count) == FileResult::Failed && count == 0 && !session.poisoned());
  assert(io.files.at("events.csv") == "abcde" && token(file) == changed);
  char out[8];
  const auto seeks = io.calls[Op::Seek];
  assert(file.readAt(UINT64_MAX, out, 1, count) == FileResult::Failed && count == 0);
  assert(file.readAt(0, out, 5, count) == FileResult::Failed && count == 0);
  assert(file.readAt(5, out, 1, count) == FileResult::Failed && count == 0);
  assert(io.calls[Op::Seek] == seeks);
  assert(file.readAt(5, out, 0, count) == FileResult::Ok && count == 0);
  assert(file.append(nullptr, 1, count) == FileResult::Failed);
  assert(file.append(nullptr, 0, count) == FileResult::Ok && token(file) == changed);
  file.close();
  FatFsFileStorage invalid(session, {9}), zero(session, {0});
  assert(invalid.open("events.csv") == FileResult::Failed && zero.open("events.csv") == FileResult::Failed);
  assert(file.open("temperature.csv") == FileResult::Ok); const auto other = token(file); file.close();
  assert(session.beforeReplacement("events.csv")); io.files["events.csv"] = "xxxxx";
  assert(file.open("events.csv") == FileResult::Ok && token(file) != changed); file.close();
  assert(file.open("temperature.csv") == FileResult::Ok && token(file) == other);
  assert(!session.beforeReplacement("events.csv")); // External replacement denied under any lease.
}
static void progressFailures() {
  for (Op op : {Op::Read, Op::Write}) {
    for (auto result : {Result::Ok, Result::Failed, Result::Unavailable}) {
      for (size_t progress : {size_t(0), size_t(2)}) {
        FakeFatFsIo io; io.files["events.csv"] = "abcd";
        FatFsSession session(io); FatFsFileStorage file(session, limits);
        assert(file.open("events.csv") == FileResult::Ok);
        io.failNext(op, result, progress); char out[4]; size_t count = 99;
        const auto r = op == Op::Read ? file.readAt(0, out, 4, count) : file.append("efgh", 4, count);
        assert(r != FileResult::Ok && count == progress && session.poisoned() && io.active.empty());
        uint64_t invalid = 99; assert(file.generation(invalid) != FileResult::Ok && invalid == 0);
        const auto nativeCalls = io.calls;
        assert(file.flush() != FileResult::Ok && file.append("z", 1, count) != FileResult::Ok);
        file.close(); assert(file.open("events.csv") != FileResult::Ok && io.calls == nativeCalls);
        assert(io.files.at("events.csv") == (op == Op::Write ? "abcd" + std::string("efgh", progress) : "abcd"));
      }
    }
  }
}
static void operationFailures() {
  for (Op op : {Op::Open, Op::Size, Op::Seek, Op::Sync, Op::Finalize, Op::Identity}) {
    for (auto failure : {Result::Failed, Result::Unavailable}) {
      FakeFatFsIo io; io.files["events.csv"] = "abcd";
      FatFsSession session(io); FatFsFileStorage file(session, limits);
      assert(file.open("events.csv") == FileResult::Ok);
      io.failNext(op, failure); uint64_t size = 0; size_t count = 0; char out[4];
      const auto r = op == Op::Seek ? file.readAt(0, out, 4, count) :
          (op == Op::Sync || op == Op::Finalize ? file.flush() : file.size(size));
      assert(r == (failure == Result::Unavailable ? FileResult::Unavailable : FileResult::Failed));
      assert(session.poisoned() && io.active.empty());
      const auto calls = io.calls;
      io.available = true; io.fault.at = 0;
      assert(file.flush() != FileResult::Ok && io.calls == calls);
    }
  }
  FakeFatFsIo io; io.failNext(Op::Open);
  FatFsSession session(io); FatFsFileStorage file(session, limits);
  assert(file.open("events.csv") == FileResult::Failed && session.poisoned());
  assert(io.calls[Op::Finalize] == 0); // Failed native open owned no handle.
}
static void incarnationAndExhaustion() {
  FakeFatFsIo io; io.files["events.csv"] = "abcd";
  FatFsSession session(io); FatFsFileStorage file(session, limits);
  assert(file.open("events.csv") == FileResult::Ok); const auto id = token(file);
  ++io.epoch; uint64_t invalid = id;
  assert(file.generation(invalid) == FileResult::Unavailable && invalid == 0 && session.poisoned());
  file.close(); assert(file.open("events.csv") == FileResult::Unavailable);
  FakeFatFsIo during; during.files["events.csv"] = ""; during.remountAfterWrite = true;
  FatFsSession ds(during); FatFsFileStorage df(ds, limits); size_t written = 0;
  assert(df.open("events.csv") == FileResult::Ok);
  assert(df.append("x", 1, written) == FileResult::Unavailable && written == 1 && ds.poisoned());
  FakeFatFsIo exhausted; exhausted.files["events.csv"] = "";
  FatFsSession es(exhausted, UINT64_MAX - 1); FatFsFileStorage ef(es, limits);
  assert(ef.open("events.csv") == FileResult::Ok && token(ef) == UINT64_MAX - 1);
  assert(ef.append("x", 1, written) == FileResult::Failed && written == 0 && es.poisoned());
  assert(exhausted.calls[Op::Write] == 0 && exhausted.files.at("events.csv").empty());
  FakeFatFsIo retired;
  { FatFsSession first(retired); first.invalidate(); }
  FatFsSession reused(retired); assert(reused.poisoned()); // No fresh wrapper around retired I/O.
  FakeFatFsIo post; post.files["events.csv"] = ""; post.wrongSizeAfterWrite = true;
  FatFsSession ps(post); FatFsFileStorage pf(ps, limits);
  assert(pf.open("events.csv") == FileResult::Ok);
  assert(pf.append("x", 1, written) == FileResult::Failed && ps.poisoned() && written == 1);
  FakeFatFsIo lost; lost.files["events.csv"] = ""; lost.unavailableAfterWrite = true;
  FatFsSession ls(lost); FatFsFileStorage lf(ls, limits);
  assert(lf.open("events.csv") == FileResult::Ok);
  assert(lf.append("x", 1, written) == FileResult::Unavailable && written == 1 && ls.poisoned());
  assert(lost.files.at("events.csv") == "x" && lost.active.empty());
}
static Record eventRecord() {
  Factory factory("d2-test"); Record r;
  assert(factory.event(r, 1, Event::Boot, "quoted, \"value\"\r\nnext")); return r;
}
static void csvAndRecovery() {
  const auto event = eventRecord();
  FakeFatFsIo io; FatFsSession session(io); FatFsFileStorage file(session, limits);
  CsvStorageSink sink(file, 7);
  assert(complete(sink, event) == WriteResult::Accepted);
  assert(io.files.at("events.csv") == std::string(EVENT_HEADER) + csv(event));
  const auto writes = io.calls[Op::Write];
  assert(complete(sink, event) == WriteResult::Accepted && io.calls[Op::Write] == writes);
  for (const auto& malformed : {std::string("wrong header\r\n"), std::string(EVENT_HEADER) + "\"partial"}) {
    FakeFatFsIo bad; bad.files["events.csv"] = malformed;
    FatFsSession bs(bad); FatFsFileStorage bf(bs, limits); CsvStorageSink bcsv(bf, 11);
    assert(complete(bcsv, event) == WriteResult::Failed && bcsv.recoveryRequired());
    assert(bad.files.at("events.csv") == malformed && bad.calls[Op::Write] == 0);
  }
  // Every native finalization through post-write publication can block acceptance.
  for (unsigned close = 1; close <= 6; ++close) {
    FakeFatFsIo broken; broken.files["events.csv"] = EVENT_HEADER;
    FatFsSession bs(broken); FatFsFileStorage bf(bs, limits); CsvStorageSink bcsv(bf);
    broken.fault = {Op::Finalize, close, Result::Failed, 0};
    assert(bcsv.write(event) == WriteResult::Failed && bs.poisoned());
    assert(broken.calls[Op::Finalize] == close);
  }
  FakeFatFsIo uncertain; uncertain.files["events.csv"] = EVENT_HEADER;
  FatFsSession us(uncertain); FatFsFileStorage uf(us, limits); CsvStorageSink u(uf);
  uncertain.fault = {Op::Sync, 2, Result::Failed, 0}; // Entire row written, append sync fails.
  assert(u.write(event) == WriteResult::Failed && us.poisoned());
  const auto stored = uncertain.files.at("events.csv");
  assert(stored == std::string(EVENT_HEADER) + csv(event));
  assert(u.write(event) == WriteResult::Failed); // No automatic trusted reuse.
  // Explicit cold-restart fixture: media bytes survive, all backend/cache state is new.
  // Reintroducing this record is a test input, not persistent production RAM queue.
  FakeFatFsIo cold; cold.files = uncertain.files;
  FatFsSession cs(cold); FatFsFileStorage cf(cs, limits); CsvStorageSink c(cf, 13);
  assert(complete(c, event) == WriteResult::Accepted);
  assert(cold.files.at("events.csv") == stored && cold.calls[Op::Write] == 0);
  // Replacing same-size content between scan opportunities must invalidate the cache.
  FakeFatFsIo replacement; replacement.files["events.csv"] = stored;
  FatFsSession rs(replacement); FatFsFileStorage rf(rs, limits); CsvStorageSink r(rf, 7);
  assert(r.write(event) == WriteResult::InProgress);
  assert(rs.beforeReplacement("events.csv")); replacement.files["events.csv"][0] = 'X';
  assert(r.write(event) == WriteResult::Failed && r.recoveryRequired());
  assert(replacement.calls[Op::Write] == 0);
}
static void queueAndCoordinator() {
  FakeFatFsIo io; FatFsSession session(io); FatFsFileStorage file(session, limits);
  CsvStorageSink sink(file, 7); Coordinator<> coordinator;
  assert(coordinator.begin("coordinator-d2", 0));
  const auto before = coordinator.queued();
  assert(coordinator.service(sink, 0) && coordinator.queued() == before);
  assert(coordinator.health() == Health::Unknown && coordinator.failed() == 0);
  assert(!coordinator.service(sink, 999));
  for (uint32_t now = 1000; coordinator.queued() && now < 100000; now += 1000)
    coordinator.service(sink, now);
  assert(coordinator.queued() == 0 && coordinator.accepted() == 1 && coordinator.failed() == 0);
  coordinator.event(100001, Event::SensorError); const auto pending = *coordinator.front();
  io.failNext(Op::Identity, Result::Unavailable); // Warm scan need not read again.
  assert(coordinator.service(sink, 101000) && coordinator.health() == Health::Unavailable);
  assert(coordinator.front()->sequence == pending.sequence && session.poisoned());
  assert(coordinator.accepted() == 1);
  const auto calls = io.calls;
  coordinator.service(sink, 102000); assert(io.calls == calls && coordinator.front()->sequence == pending.sequence);
  Factory factory("priority"); Record boot, routine, high, low;
  assert(factory.event(boot, 0, Event::Boot));
  assert(factory.temperature(routine, 1, 4, Status::Normal, true));
  assert(factory.event(high, 2, Event::TemperatureHigh));
  assert(factory.event(low, 3, Event::TemperatureLow));
  Queue<3> queue; assert(queue.push(boot) && queue.push(routine) && queue.push(high));
  assert(queue.service(sink) == WriteResult::Unavailable && queue.size() == 3);
  assert(queue.push(low) && queue.dropped() == 1 && queue.front()->sequence == boot.sequence);
  assert(!queue.push(routine) && queue.dropped() == 2 && queue.size() == 3);
}
int main() {
  ownershipAndFinalization(); std::cout << "PASS ownership/create/preserve/finalization lifecycle\n";
  boundsAndGeneration(); std::cout << "PASS limits/bounds/generation/independent destinations\n";
  progressFailures(); std::cout << "PASS zero/short/partial progress plus errors/poison\n";
  operationFailures(); std::cout << "PASS open/size/read positioning/sync/finalize/identity failures\n";
  incarnationAndExhaustion(); std::cout << "PASS incarnation/exhaustion/post-write size verification\n";
  csvAndRecovery(); std::cout << "PASS CSV/finalization gates/cold reconciliation/replacement\n";
  queueAndCoordinator(); std::cout << "PASS queue retention/InProgress/cadence/priority/loss\n";
}
