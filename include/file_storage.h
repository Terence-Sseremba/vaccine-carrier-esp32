#pragma once

#include <cstddef>
#include <cstdint>

namespace logging {

enum class FileResult { Ok, Unavailable, Failed };

// A successful open holds an exclusive content lease until close (including media
// replacement). Backends unable to provide this must fail open. Generation tokens
// never repeat across content changes or replacement; exhaustion fails closed.
// Tokens are per destination: unrelated mutations must not change this token.
// Ordinary reopen preserves it; remount/replacement must use a new incarnation.
// Every operation requires the lease; loss must fail before reporting success.
// Exclusive lease excludes external changes between token checks and mutation.
// close is idempotent; flush reports all acceptance-relevant errors before close.
// One active file, one writer. All counts are bytes; append reports actual bytes.
// Implementations must make readAt/size observe their own completed append calls.
class FileStorage {
 public:
  virtual ~FileStorage() = default;
  virtual FileResult open(const char* path) = 0; // Create if absent.
  virtual void close() = 0;
  virtual FileResult generation(uint64_t& token) = 0;
  virtual FileResult size(uint64_t& bytes) = 0;
  virtual FileResult readAt(uint64_t offset, char* out, size_t length, size_t& read) = 0;
  virtual FileResult append(const char* data, size_t length, size_t& written) = 0;
  virtual FileResult flush() = 0;
  virtual FileResult truncate(uint64_t size) = 0;
};

} // namespace logging
