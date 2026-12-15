#include "fatfs_file_storage.h"
#include <cstring>

namespace logging {
FatFsSession::FatFsSession(FatFsIo& io, uint64_t firstToken) : io_(io), next_(firstToken) {
  if (io_.session_ || io_.retired_ || !firstToken) { poisoned_ = true; return; }
  io_.session_ = this;
  bound_ = true;
}
FatFsSession::~FatFsSession() {
  // Session outlives its FileStorage objects and owns the I/O boundary lifetime.
  if (bound_) { io_.retired_ = true; io_.session_ = nullptr; }
}
int FatFsSession::destination(const char* path) {
  if (!path) return -1;
  if (std::strcmp(path, "temperature.csv") == 0) return 0;
  if (std::strcmp(path, "events.csv") == 0) return 1;
  return -1;
}
FileResult FatFsSession::poison(FileResult reason) {
  if (!poisoned_) failure_ = reason;
  poisoned_ = true;
  if (bound_) io_.retired_ = true;
  tokens_[0] = tokens_[1] = 0; // No valid continuity result can escape afterward.
  return failure_;
}
void FatFsSession::invalidate() { poison(FileResult::Unavailable); }
bool FatFsSession::allocate(unsigned destination) {
  // Reserve UINT64_MAX (the CSV cache's untrusted sentinel), never wrap/reuse.
  if (!next_ || next_ == UINT64_MAX) { poison(FileResult::Failed); return false; }
  tokens_[destination] = next_++;
  return true;
}
FileResult FatFsSession::check() {
  if (poisoned_ || !bound_) return failure_;
  uint64_t observed = 0;
  const auto result = io_.incarnation(observed);
  if (result != FatFsResult::Ok || !observed)
    return poison(result == FatFsResult::Unavailable ? FileResult::Unavailable : FileResult::Failed);
  if (observed_ && incarnation_ != observed) return poison(FileResult::Unavailable);
  incarnation_ = observed; observed_ = true;
  return FileResult::Ok;
}
bool FatFsSession::beforeReplacement(const char* path) {
  const int d = destination(path);
  if (owner_ || d < 0 || check() != FileResult::Ok) return false;
  return allocate(static_cast<unsigned>(d));
}
FatFsFileStorage::FatFsFileStorage(FatFsSession& session, FatFsLimits limits)
    : session_(session), limits_(limits) {
  valid_ = limits.maxFileBytes > 0 && limits.maxFileBytes <= session.io_.maxOffset();
}
const char* FatFsFileStorage::path() const {
  return destination_ == 0 ? "temperature.csv" : "events.csv";
}
FileResult FatFsFileStorage::map(FatFsResult r) {
  return r == FatFsResult::Ok ? FileResult::Ok :
      r == FatFsResult::Unavailable ? FileResult::Unavailable : FileResult::Failed;
}
FileResult FatFsFileStorage::ready() {
  if (!valid_ || destination_ < 0 || session_.owner_ != this) return FileResult::Failed;
  return session_.check();
}
FileResult FatFsFileStorage::nativeOpen(bool mayCreate) {
  auto result = session_.io_.open(path(), false);
  if (result == FatFsResult::NotFound && mayCreate) {
    // Reservation happens before any possibly successful file creation.
    if (!session_.allocate(static_cast<unsigned>(destination_))) return FileResult::Failed;
    result = session_.io_.open(path(), true);
  }
  if (result != FatFsResult::Ok) return session_.poison(map(result));
  return FileResult::Ok;
}
FileResult FatFsFileStorage::finish(FatFsResult result, bool synchronize) {
  if (result == FatFsResult::Ok && synchronize) result = session_.io_.sync();
  const auto finalized = session_.io_.finalize(); // Always observed before success.
  if (result == FatFsResult::Ok) result = finalized;
  if (result != FatFsResult::Ok) return session_.poison(map(result));
  return session_.check(); // Also reject incarnation loss during an operation.
}
FileResult FatFsFileStorage::open(const char* requested) {
  const int d = FatFsSession::destination(requested);
  if (!valid_ || d < 0 || session_.owner_) return FileResult::Failed;
  auto result = session_.check();
  if (result != FileResult::Ok) return result;
  session_.owner_ = this; destination_ = d;
  if (!session_.tokens_[d] && !session_.allocate(static_cast<unsigned>(d))) {
    close(); return FileResult::Failed;
  }
  result = nativeOpen(true);
  if (result == FileResult::Ok) {
    uint64_t bytes = 0;
    auto native = session_.io_.size(bytes);
    if (native == FatFsResult::Ok && bytes > limits_.maxFileBytes) native = FatFsResult::Failed;
    result = finish(native, true); // Covers create and its close errors too.
  }
  if (result != FileResult::Ok) close();
  return result;
}
void FatFsFileStorage::close() {
  if (session_.owner_ == this) session_.owner_ = nullptr;
  destination_ = -1;
}
FileResult FatFsFileStorage::generation(uint64_t& token) {
  token = 0;
  const auto r = ready();
  if (r == FileResult::Ok) token = session_.tokens_[destination_];
  return r;
}
FileResult FatFsFileStorage::size(uint64_t& bytes) {
  bytes = 0;
  auto result = ready(); if (result != FileResult::Ok) return result;
  result = nativeOpen(false); if (result != FileResult::Ok) return result;
  uint64_t observed = 0;
  auto native = session_.io_.size(observed);
  if (native == FatFsResult::Ok && observed > limits_.maxFileBytes) native = FatFsResult::Failed;
  result = finish(native, false);
  if (result == FileResult::Ok) bytes = observed;
  return result;
}
FileResult FatFsFileStorage::readAt(uint64_t offset, char* out, size_t length, size_t& count) {
  count = 0;
  auto result = ready(); if (result != FileResult::Ok) return result;
  if ((!out && length) || offset > limits_.maxFileBytes ||
      length > limits_.maxFileBytes - offset || length > session_.io_.maxTransfer())
    return FileResult::Failed;
  result = nativeOpen(false); if (result != FileResult::Ok) return result;
  uint64_t bytes = 0; auto native = session_.io_.size(bytes);
  if (native == FatFsResult::Ok && (bytes > limits_.maxFileBytes || offset > bytes || length > bytes - offset)) {
    const auto closed = finish(FatFsResult::Ok, false);
    return closed == FileResult::Ok ? FileResult::Failed : closed;
  }
  if (native == FatFsResult::Ok) native = session_.io_.seek(offset);
  if (native == FatFsResult::Ok && length) native = session_.io_.read(out, length, count);
  if (count > length) { count = 0; native = FatFsResult::Failed; }
  if (native == FatFsResult::Ok && count != length) native = FatFsResult::Failed;
  return finish(native, false);
}
FileResult FatFsFileStorage::append(const char* data, size_t length, size_t& count) {
  count = 0;
  auto result = ready(); if (result != FileResult::Ok) return result;
  if ((!data && length) || length > limits_.maxFileBytes || length > session_.io_.maxTransfer())
    return FileResult::Failed;
  result = nativeOpen(false); if (result != FileResult::Ok) return result;
  uint64_t bytes = 0; auto native = session_.io_.size(bytes);
  if (native == FatFsResult::Ok && (bytes > limits_.maxFileBytes || length > limits_.maxFileBytes - bytes)) {
    const auto closed = finish(FatFsResult::Ok, false);
    return closed == FileResult::Ok ? FileResult::Failed : closed;
  }
  if (native == FatFsResult::Ok) native = session_.io_.seek(bytes);
  if (native == FatFsResult::Ok && length) {
    if (!session_.allocate(static_cast<unsigned>(destination_))) native = FatFsResult::Failed;
    else native = session_.io_.write(data, length, count);
  }
  if (count > length) { count = 0; native = FatFsResult::Failed; }
  if (native == FatFsResult::Ok && count != length) native = FatFsResult::Failed;
  // A complete write must also have the expected size before it can succeed.
  if (native == FatFsResult::Ok) {
    uint64_t after = 0; native = session_.io_.size(after);
    if (native == FatFsResult::Ok && after != bytes + length) native = FatFsResult::Failed;
  }
  return finish(native, true);
}
FileResult FatFsFileStorage::flush() {
  auto result = ready(); if (result != FileResult::Ok) return result;
  result = nativeOpen(false); if (result != FileResult::Ok) return result;
  return finish(FatFsResult::Ok, true);
}
FileResult FatFsFileStorage::truncate(uint64_t) { return FileResult::Failed; }
} // namespace logging
