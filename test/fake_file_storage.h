#pragma once

#include "file_storage.h"
#include <algorithm>
#include <map>
#include <string>
#include <vector>

struct FakeFileStorage : logging::FileStorage {
  enum class Op { Open, Size, Read, Append, Flush, Truncate };
  struct Fault {
    Op op;
    unsigned call;
    logging::FileResult result;
    size_t bytes = static_cast<size_t>(-1); // Append byte limit.
    bool discard = false; // Simulate flush failure losing uncommitted bytes.
  };
  std::map<std::string, std::string> files, committed;
  std::vector<Fault> faults;
  std::map<Op, unsigned> calls;
  bool available = true;
  uint64_t revision = 0;
  logging::FileResult generation(uint64_t& token) override {
    token = revision; return available ? logging::FileResult::Ok : logging::FileResult::Unavailable;
  }
  std::string active;

  void inject(Op op, unsigned call, logging::FileResult result,
              size_t bytes = static_cast<size_t>(-1), bool discard = false) {
    faults.push_back({op, call, result, bytes, discard});
  }
  void setFile(const std::string& name, const std::string& bytes) {
    files[name] = bytes; committed[name] = bytes; ++revision;
  }
  const std::string& bytes(const std::string& name) const { return files.at(name); }

  logging::FileResult open(const char* path) override {
    const Fault* f = fault(Op::Open);
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    active = path;
    if (files.try_emplace(active).second) ++revision;
    committed.try_emplace(active);
    return logging::FileResult::Ok;
  }
  void close() override { active.clear(); }
  logging::FileResult size(uint64_t& n) override {
    const Fault* f = fault(Op::Size);
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    n = files.at(active).size(); return logging::FileResult::Ok;
  }
  logging::FileResult readAt(uint64_t offset, char* out, size_t length, size_t& read) override {
    const Fault* f = fault(Op::Read);
    read = 0;
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    const auto& data = files.at(active);
    if (offset > data.size()) return logging::FileResult::Failed;
    read = std::min(length, data.size() - static_cast<size_t>(offset));
    data.copy(out, read, static_cast<size_t>(offset));
    return logging::FileResult::Ok;
  }
  logging::FileResult append(const char* data, size_t length, size_t& written) override {
    const Fault* f = fault(Op::Append);
    written = 0;
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    written = f ? std::min(length, f->bytes) : length;
    files.at(active).append(data, written); if (written) ++revision;
    return logging::FileResult::Ok;
  }
  logging::FileResult flush() override {
    const Fault* f = fault(Op::Flush);
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) {
      if (f->discard) { files.at(active) = committed.at(active); ++revision; }
      return f->result;
    }
    committed[active] = files.at(active);
    return logging::FileResult::Ok;
  }
  logging::FileResult truncate(uint64_t n) override {
    const Fault* f = fault(Op::Truncate);
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    if (n > files.at(active).size()) return logging::FileResult::Failed;
    files.at(active).resize(static_cast<size_t>(n)); ++revision;
    return logging::FileResult::Ok;
  }
 private:
  const Fault* fault(Op op) {
    const unsigned call = ++calls[op];
    for (const auto& f : faults) if (f.op == op && f.call == call) return &f;
    return nullptr;
  }
};
