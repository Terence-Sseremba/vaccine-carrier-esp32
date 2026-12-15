#pragma once
#include "fatfs_file_storage.h"

// This isolated binding is not instantiated by production. Host tests exercise
// FatFsIo; target compilation/native execution remain separate evidence.
#if defined(ARDUINO_ARCH_ESP32)
#include <ff.h>
namespace logging {
class FatFsVolume {
 public:
  FatFsVolume() = default;
  virtual ~FatFsVolume() = default;
  FatFsVolume(const FatFsVolume&) = delete;
  FatFsVolume& operator=(const FatFsVolume&) = delete;
  // Supplied by a future exclusive mount owner, never inferred from file size.
  // Must report loss/remount; no card-detect or physical guarantee is assumed.
  virtual FatFsResult incarnation(uint64_t& value) = 0;
 private:
  friend class DirectFatFsIo;
  const void* ioOwner_ = nullptr;
  bool retired_ = false;
};
class DirectFatFsIo final : public FatFsIo {
 public:
  // Explicit FatFs volume prefix (ending in '/'), supplied only after mounting.
  DirectFatFsIo(FatFsVolume& volume, const char* prefix);
  ~DirectFatFsIo() override;
  FatFsResult incarnation(uint64_t&) override;
  FatFsResult open(const char*, bool createNew) override;
  FatFsResult size(uint64_t&) override;
  FatFsResult seek(uint64_t) override;
  FatFsResult read(char*, size_t, size_t&) override;
  FatFsResult write(const char*, size_t, size_t&) override;
  FatFsResult sync() override;
  FatFsResult finalize() override;
  uint64_t maxOffset() const override;
  uint64_t maxTransfer() const override;
 private:
  static FatFsResult map(FRESULT);
  FatFsVolume& volume_;
  FIL file_{};
  char prefix_[64] = {};
  bool valid_ = false, opened_ = false;
};
} // namespace logging
#endif
