#pragma once
#include "fatfs_file_storage.h"
#include <algorithm>
#include <cassert>
#include <map>
#include <string>

struct FakeFatFsIo : logging::FatFsIo {
  using Result = logging::FatFsResult;
  enum class Op { Identity, Open, Size, Seek, Read, Write, Sync, Finalize };
  struct Fault {
    Op op = Op::Open;
    unsigned at = 0;
    Result result = Result::Failed;
    size_t count = 0;
  } fault;
  std::map<std::string, std::string> files;
  std::map<Op, unsigned> calls;
  std::string active;
  uint64_t epoch = 1, offsetLimit = UINT32_MAX, transferLimit = UINT32_MAX;
  size_t position = 0;
  bool available = true;
  bool wrongSizeAfterWrite = false, didWrite = false;
  bool remountAfterWrite = false;
  bool unavailableAfterWrite = false;
  void failNext(Op op, Result result = Result::Failed, size_t count = 0) {
    fault = {op, calls[op] + 1, result, count};
  }
  bool hit(Op op) { return ++calls[op] == fault.at && op == fault.op; }
  Result incarnation(uint64_t& value) override {
    value = 0;
    if (hit(Op::Identity)) return fault.result;
    if (!available) return Result::Unavailable;
    value = epoch; return Result::Ok;
  }
  Result open(const char* path, bool create) override {
    const bool failure = hit(Op::Open);
    if (!available) return Result::Unavailable;
    if (failure) return fault.result;
    assert(active.empty());
    if (!files.count(path) && !create) return Result::NotFound;
    if (files.count(path) && create) return Result::Failed;
    if (create) files[path] = "";
    active = path; position = 0; return Result::Ok;
  }
  Result size(uint64_t& bytes) override {
    bytes = 0;
    if (hit(Op::Size)) return fault.result;
    if (!available) return Result::Unavailable;
    assert(!active.empty());
    bytes = files.at(active).size() + (wrongSizeAfterWrite && didWrite ? 1 : 0);
    return Result::Ok;
  }
  Result seek(uint64_t offset) override {
    if (hit(Op::Seek)) return fault.result;
    if (!available) return Result::Unavailable;
    assert(!active.empty() && offset <= files.at(active).size());
    position = static_cast<size_t>(offset); return Result::Ok;
  }
  Result read(char* bytes, size_t length, size_t& count) override {
    const bool failure = hit(Op::Read);
    count = 0;
    if (!available) return Result::Unavailable;
    assert(!active.empty());
    count = std::min(length, files.at(active).size() - position);
    if (failure) count = std::min(count, fault.count);
    files.at(active).copy(bytes, count, position); position += count;
    return failure ? fault.result : Result::Ok;
  }
  Result write(const char* bytes, size_t length, size_t& count) override {
    const bool failure = hit(Op::Write);
    count = 0;
    if (!available) return Result::Unavailable;
    assert(!active.empty() && position == files.at(active).size());
    count = failure ? std::min(length, fault.count) : length;
    files.at(active).append(bytes, count); position += count; didWrite = true;
    if (remountAfterWrite) ++epoch;
    if (unavailableAfterWrite) available = false;
    return failure ? fault.result : Result::Ok;
  }
  Result sync() override {
    const bool failure = hit(Op::Sync);
    if (!available) return Result::Unavailable;
    assert(!active.empty()); return failure ? fault.result : Result::Ok;
  }
  Result finalize() override {
    const bool failure = hit(Op::Finalize);
    assert(!active.empty()); active.clear();
    if (!available) return Result::Unavailable;
    return failure ? fault.result : Result::Ok;
  }
  uint64_t maxOffset() const override { return offsetLimit; }
  uint64_t maxTransfer() const override { return transferLimit; }
};
