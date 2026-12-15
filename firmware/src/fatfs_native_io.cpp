#include "fatfs_native_io.h"
#if defined(ARDUINO_ARCH_ESP32)
#include <cstring>
#include <limits>

namespace logging {
DirectFatFsIo::DirectFatFsIo(FatFsVolume& volume, const char* prefix) : volume_(volume) {
  if (!prefix) return;
  size_t n = 0;
  while (n < sizeof prefix_ && prefix[n]) ++n;
  if (!n || n == sizeof prefix_ || prefix[n - 1] != '/') return;
  if (volume_.ioOwner_ || volume_.retired_) return;
  volume_.ioOwner_ = this;
  std::memcpy(prefix_, prefix, n + 1); valid_ = true;
}
DirectFatFsIo::~DirectFatFsIo() {
  // The backend has already finalized every native handle. Never hide I/O here.
  if (volume_.ioOwner_ == this) {
    volume_.ioOwner_ = nullptr;
    volume_.retired_ = true;
  }
}
FatFsResult DirectFatFsIo::map(FRESULT r) {
  if (r == FR_OK) return FatFsResult::Ok;
  if (r == FR_NO_FILE) return FatFsResult::NotFound;
  if (r == FR_NOT_READY || r == FR_NOT_ENABLED || r == FR_INVALID_DRIVE)
    return FatFsResult::Unavailable;
  return FatFsResult::Failed; // Includes ambiguous disk errors and invalid objects.
}
FatFsResult DirectFatFsIo::incarnation(uint64_t& value) {
  value = 0;
  return valid_ ? volume_.incarnation(value) : FatFsResult::Failed;
}
FatFsResult DirectFatFsIo::open(const char* destination, bool createNew) {
  if (!valid_ || opened_ || !destination) return FatFsResult::Failed;
  if (std::strcmp(destination, "temperature.csv") && std::strcmp(destination, "events.csv"))
    return FatFsResult::Failed;
  char path[96];
  const size_t prefixLength = std::strlen(prefix_), nameLength = std::strlen(destination);
  if (prefixLength + nameLength >= sizeof path) return FatFsResult::Failed;
  std::memcpy(path, prefix_, prefixLength);
  std::memcpy(path + prefixLength, destination, nameLength + 1);
  const auto result = f_open(&file_, path, FA_READ | FA_WRITE |
      (createNew ? FA_CREATE_NEW : FA_OPEN_EXISTING));
  opened_ = result == FR_OK;
  return map(result);
}
FatFsResult DirectFatFsIo::size(uint64_t& bytes) {
  bytes = 0;
  if (!opened_) return FatFsResult::Failed;
  bytes = f_size(&file_); // Cached native metadata; not a media-presence proof.
  return f_error(&file_) ? FatFsResult::Failed : FatFsResult::Ok;
}
FatFsResult DirectFatFsIo::seek(uint64_t offset) {
  if (!opened_ || offset > maxOffset()) return FatFsResult::Failed;
  const auto result = f_lseek(&file_, static_cast<FSIZE_t>(offset));
  if (result == FR_OK && f_tell(&file_) != offset) return FatFsResult::Failed;
  return map(result);
}
FatFsResult DirectFatFsIo::read(char* bytes, size_t length, size_t& count) {
  count = 0;
  if (!opened_ || length > maxTransfer() || (!bytes && length)) return FatFsResult::Failed;
  UINT actual = 0;
  const auto result = f_read(&file_, bytes, static_cast<UINT>(length), &actual);
  count = actual; return map(result);
}
FatFsResult DirectFatFsIo::write(const char* bytes, size_t length, size_t& count) {
  count = 0;
  if (!opened_ || length > maxTransfer() || (!bytes && length)) return FatFsResult::Failed;
  UINT actual = 0;
  const auto result = f_write(&file_, bytes, static_cast<UINT>(length), &actual);
  count = actual; return map(result);
}
FatFsResult DirectFatFsIo::sync() {
  return opened_ ? map(f_sync(&file_)) : FatFsResult::Failed;
}
FatFsResult DirectFatFsIo::finalize() {
  if (!opened_) return FatFsResult::Failed;
  const auto result = f_close(&file_);
  opened_ = false; // A failed close retires the entire boundary/session.
  return map(result);
}
uint64_t DirectFatFsIo::maxOffset() const { return std::numeric_limits<FSIZE_t>::max(); }
uint64_t DirectFatFsIo::maxTransfer() const { return std::numeric_limits<UINT>::max(); }
} // namespace logging
#endif
