#pragma once

#include "file_storage.h"
#include <algorithm>
#include <map>
#include <string>
#include <vector>

struct FakeFileStorage : logging::FileStorage {
  enum class Op { Open, Size, Read, Append, Flush, Truncate, Generation };
  struct Fault {
    Op op;
    unsigned call;
    logging::FileResult result;
    size_t bytes = static_cast<size_t>(-1); // Append byte limit.
    bool discard = false; // Simulate flush failure losing uncommitted bytes.
  };
 private:
  std::map<std::string, std::string> files, committed;
  std::map<std::string, uint64_t> tokens;
  uint64_t nextToken = 1;
  std::string active;
 public:
  std::vector<Fault> faults;
  std::map<Op, unsigned> calls;
  bool available = true;
  logging::FileResult generation(uint64_t& token) override {
    const Fault* f = fault(Op::Generation);
    if (!available) return logging::FileResult::Unavailable;
    if (active.empty()) return logging::FileResult::Failed;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    token = tokens.at(active); return logging::FileResult::Ok;
  }
  void exhaustTokens() { nextToken = 0; } // Explicit exhaustion fault, never wraps.
  void loseLease() { active.clear(); }
  bool violateLease(const std::string& name, const std::string& data) {
    return replace(name, data); // Deliberate contract violation only.
  }

  void inject(Op op, unsigned call, logging::FileResult result,
              size_t bytes = static_cast<size_t>(-1), bool discard = false) {
    faults.push_back({op, call, result, bytes, discard});
  }
  bool setFile(const std::string& name, const std::string& bytes) {
    if (!active.empty()) return false;
    return replace(name, bytes);
  }
  const std::string& bytes(const std::string& name) const { return files.at(name); }

  logging::FileResult open(const char* path) override {
    const Fault* f = fault(Op::Open);
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    if (!active.empty()) return logging::FileResult::Failed;
    if (!files.count(path) && !replace(path, "")) return logging::FileResult::Failed;
    active = path;
    return logging::FileResult::Ok;
  }
  void close() override { active.clear(); }
  logging::FileResult size(uint64_t& n) override {
    const Fault* f = fault(Op::Size);
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    if (active.empty()) return logging::FileResult::Failed;
    n = files.at(active).size(); return logging::FileResult::Ok;
  }
  logging::FileResult readAt(uint64_t offset, char* out, size_t length, size_t& read) override {
    const Fault* f = fault(Op::Read);
    read = 0;
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    if (active.empty()) return logging::FileResult::Failed;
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
    if (active.empty() || !nextToken) return logging::FileResult::Failed;
    written = f ? std::min(length, f->bytes) : length;
    files.at(active).append(data, written); if (written) tokens[active] = allocate();
    return logging::FileResult::Ok;
  }
  logging::FileResult flush() override {
    const Fault* f = fault(Op::Flush);
    if (!available) return logging::FileResult::Unavailable;
    if (active.empty()) return logging::FileResult::Failed;
    if (f && f->result != logging::FileResult::Ok) {
      if (f->discard) {
        if (!nextToken) return logging::FileResult::Failed;
        files.at(active) = committed.at(active); tokens[active] = allocate();
      }
      return f->result;
    }
    committed[active] = files.at(active);
    return logging::FileResult::Ok;
  }
  logging::FileResult truncate(uint64_t n) override {
    const Fault* f = fault(Op::Truncate);
    if (!available) return logging::FileResult::Unavailable;
    if (f && f->result != logging::FileResult::Ok) return f->result;
    if (active.empty() || !nextToken) return logging::FileResult::Failed;
    if (n > files.at(active).size()) return logging::FileResult::Failed;
    files.at(active).resize(static_cast<size_t>(n)); tokens[active] = allocate();
    return logging::FileResult::Ok;
  }
 private:
  uint64_t allocate() {
    const uint64_t token = nextToken;
    nextToken = nextToken == UINT64_MAX ? 0 : nextToken + 1;
    return token;
  }
  bool replace(const std::string& name, const std::string& data) {
    if (!nextToken) return false;
    files[name] = data; committed[name] = data; tokens[name] = allocate(); return true;
  }
  const Fault* fault(Op op) {
    const unsigned call = ++calls[op];
    for (const auto& f : faults) if (f.op == op && f.call == call) return &f;
    return nullptr;
  }
};
