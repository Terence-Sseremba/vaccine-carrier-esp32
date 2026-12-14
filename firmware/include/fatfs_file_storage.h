#pragma once
#include "file_storage.h"

namespace logging {

enum class FatFsResult { Ok, NotFound, Unavailable, Failed };

// One session owns this boundary for its lifetime. Calls are synchronous, single
// context, and non-reentrant. Native handles never escape to other writers.
class FatFsIo {
 public:
  virtual ~FatFsIo() = default;
  FatFsIo() = default;
  FatFsIo(const FatFsIo&) = delete;
  FatFsIo& operator=(const FatFsIo&) = delete;
  virtual FatFsResult incarnation(uint64_t& value) = 0;
  virtual FatFsResult open(const char* destination, bool createNew) = 0;
  virtual FatFsResult size(uint64_t& bytes) = 0;
  virtual FatFsResult seek(uint64_t offset) = 0;
  virtual FatFsResult read(char* bytes, size_t length, size_t& count) = 0;
  virtual FatFsResult write(const char* bytes, size_t length, size_t& count) = 0;
  virtual FatFsResult sync() = 0;
  // Exactly one close attempt per successful native open, even after failure.
  // A failed close may leave native state uncertain; retire rather than reuse.
  virtual FatFsResult finalize() = 0;
  virtual uint64_t maxOffset() const = 0;
  virtual uint64_t maxTransfer() const = 0;
 private:
  friend class FatFsSession;
  const void* session_ = nullptr;
  bool retired_ = false;
};

class FatFsFileStorage;
class FatFsSession {
 public:
  explicit FatFsSession(FatFsIo& io, uint64_t firstToken = 1);
  ~FatFsSession();
  FatFsSession(const FatFsSession&) = delete;
  FatFsSession& operator=(const FatFsSession&) = delete;
  bool poisoned() const { return poisoned_; }
  // Lifecycle loss/remount notification. There is deliberately no reset().
  void invalidate();
  // Reserve a fresh generation BEFORE a controlled external file replacement.
  // Only permitted with no lease; an unnotified/raw change violates the model.
  bool beforeReplacement(const char* destination);
 private:
  friend class FatFsFileStorage;
  static int destination(const char* path);
  bool allocate(unsigned destination);
  FileResult check();
  FileResult poison(FileResult reason);
  FatFsIo& io_;
  const void* owner_ = nullptr;
  uint64_t tokens_[2] = {}, next_;
  uint64_t incarnation_ = 0;
  bool bound_ = false, observed_ = false, poisoned_ = false;
  FileResult failure_ = FileResult::Failed;
};

struct FatFsLimits {
  uint64_t maxFileBytes; // Required policy, no assumed production default.
};

class FatFsFileStorage : public FileStorage {
 public:
  FatFsFileStorage(FatFsSession& session, FatFsLimits limits);
  ~FatFsFileStorage() override { close(); }
  FatFsFileStorage(const FatFsFileStorage&) = delete;
  FatFsFileStorage& operator=(const FatFsFileStorage&) = delete;
  FileResult open(const char* path) override;
  void close() override; // Logical release only; no hidden native finalization.
  FileResult generation(uint64_t& token) override;
  FileResult size(uint64_t& bytes) override;
  FileResult readAt(uint64_t offset, char* out, size_t length, size_t& read) override;
  FileResult append(const char* bytes, size_t length, size_t& written) override;
  FileResult flush() override;
  FileResult truncate(uint64_t) override; // Unsupported, never mutates.
 private:
  FileResult ready();
  FileResult nativeOpen(bool mayCreate);
  FileResult finish(FatFsResult result, bool synchronize);
  static FileResult map(FatFsResult result);
  const char* path() const;
  FatFsSession& session_;
  FatFsLimits limits_;
  int destination_ = -1;
  bool valid_ = false;
};
} // namespace logging
