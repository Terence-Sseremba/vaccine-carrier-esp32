#pragma once

#include "file_storage.h"
#include "logging_core.h"

#include <cstring>

namespace logging {

enum class StorageOperation { None, Open, Size, Read, Header, Append, Flush, Truncate, Validate, Budget };
enum class StorageError { None, Unavailable, Io, ShortWrite, InvalidCsv, HeaderMismatch, AmbiguousTail, Format, Budget, Continuity };

class StorageClock {
 public:
  virtual ~StorageClock() = default;
  virtual uint64_t micros() const = 0;
};

// A synchronous, software-only sink. Scan budget limits bytes read per write call,
// not backend call latency. A budget result is InProgress and retains the queue head.
class CsvStorageSink : public Sink {
 public:
  explicit CsvStorageSink(FileStorage& files, size_t scanBudget = 512, const StorageClock* clock = nullptr)
      : files_(files), budget_(scanBudget ? scanBudget : 1), clock_(clock) {}

  WriteResult write(const Record& record) override {
    const uint64_t started = clock_ ? clock_->micros() : 0;
    const bool temperature = record.kind == Kind::Temperature;
    destination_ = temperature ? "temperature.csv" : "events.csv";
    Scan& scan = scans_[temperature ? 0 : 1];
    const char* header = temperature ? TEMPERATURE_HEADER : EVENT_HEADER;
    char expected[512]; size_t required = 0;
    if (formatCsv(record, expected, sizeof expected, required) != FormatResult::Ok)
      return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::Format, started);
    const size_t rowLength = required - 1;

    auto result = files_.open(destination_);
    if (result != FileResult::Ok)
      return finish(map(result), StorageOperation::Open, error(result), started);
    ownsFile_ = true;
    uint64_t generation = 0;
    result = files_.generation(generation);
    if (result != FileResult::Ok)
      return finish(map(result), StorageOperation::Validate, StorageError::Continuity, started);
    if (scan.generation != generation) reset(scan);
    scan.generation = generation;
    uint64_t fileSize = 0;
    result = files_.size(fileSize);
    if (result != FileResult::Ok)
      return finish(map(result), StorageOperation::Size, error(result), started);
    const size_t headerLength = std::strlen(header);
    if (fileSize == 0) {
      size_t written = 0;
      result = files_.append(header, headerLength, written);
      if (result != FileResult::Ok || written != headerLength) {
        if (result == FileResult::Ok) ++shortWrites_;
        reset(scan);
        return finish(map(result), StorageOperation::Header,
            result == FileResult::Ok ? StorageError::ShortWrite : error(result), started);
      }
      result = files_.flush();
      if (result != FileResult::Ok) {
        reset(scan);
        return finish(map(result), StorageOperation::Flush, error(result), started);
      }
      fileSize = headerLength;
      reset(scan);
      result = files_.generation(generation);
      if (result != FileResult::Ok)
        return finish(map(result), StorageOperation::Validate, StorageError::Continuity, started);
      scan.generation = generation;
    }
    if (fileSize < headerLength)
      return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::HeaderMismatch, started);
    if (scan.knownSize != fileSize) { reset(scan); scan.generation = generation; }
    scan.knownSize = fileSize;
    size_t remaining = budget_;
    while (scan.offset < fileSize && remaining) {
      char chunk[128]; size_t got = 0;
      uint64_t unread = fileSize - scan.offset;
      if (unread > sizeof chunk) unread = sizeof chunk;
      if (unread > remaining) unread = remaining;
      const size_t ask = static_cast<size_t>(unread);
      result = files_.readAt(scan.offset, chunk, ask, got);
      if (result != FileResult::Ok || got == 0 || got != ask) {
        reset(scan);
        return finish(map(result), StorageOperation::Read,
            result == FileResult::Ok ? StorageError::Io : error(result), started);
      }
      uint64_t observed = 0;
      result = files_.generation(observed);
      if (result != FileResult::Ok)
        return finish(map(result), StorageOperation::Validate, error(result), started);
      if (observed != generation)
        return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::Continuity, started);
      for (size_t i = 0; i < got; ++i) {
        const char c = chunk[i];
        if (scan.offset < headerLength) {
          if (c != header[scan.offset]) {
            reset(scan);
            return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::HeaderMismatch, started);
          }
          scan.rowStart = scan.offset + 1;
        } else {
          if (scan.rowLength == sizeof scan.row) {
            reset(scan);
            return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::InvalidCsv, started);
          }
          scan.row[scan.rowLength++] = c;
          if (c == '"') scan.quoted = !scan.quoted;
          if (scan.rowLength >= 2 && !scan.quoted &&
              scan.row[scan.rowLength - 2] == '\r' && c == '\n') {
            if (!validRow(scan.row, scan.rowLength, temperature)) {
              reset(scan);
              return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::InvalidCsv, started);
            }
            remember(scan);
          }
        }
        ++scan.offset;
      }
      remaining -= got;
    }
    if (scan.offset != fileSize)
      return finish(WriteResult::InProgress, StorageOperation::Budget, StorageError::Budget, started);

    if (scan.rowLength) {
      if (validRow(scan.row, scan.rowLength, temperature) && !scan.quoted) {
        remember(scan); // A valid final record may omit its optional CRLF.
        scan.needsSeparator = true;
      } else {
        // No durable ownership proof exists. Even a matching prefix can belong
        // to another record. Preserve it and require operator recovery.
        return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::AmbiguousTail, started);
      }
    }
    uint64_t observed = 0;
    result = files_.generation(observed);
    if (result != FileResult::Ok)
      return finish(map(result), StorageOperation::Validate, error(result), started);
    if (observed != generation)
      return finish(WriteResult::Failed, StorageOperation::Validate, StorageError::Continuity, started);
    if (scan.lastLength == rowLength && std::memcmp(scan.last, expected, rowLength) == 0)
      return finish(WriteResult::Accepted, StorageOperation::Validate, StorageError::None, started);
    if (fileSize > UINT64_MAX - rowLength - (scan.needsSeparator ? 2U : 0U))
      return finish(WriteResult::Failed, StorageOperation::Size, StorageError::Continuity, started);
    if (scan.needsSeparator) {
      const bool completingPending = scan.lastLength + 2 == rowLength &&
          std::memcmp(scan.last, expected, scan.lastLength) == 0;
      size_t written = 0;
      result = files_.append("\r\n", 2, written);
      if (result != FileResult::Ok || written != 2) {
        if (result == FileResult::Ok) ++shortWrites_;
        reset(scan);
        return finish(map(result), StorageOperation::Append,
            result == FileResult::Ok ? StorageError::ShortWrite : error(result), started);
      }
      result = files_.flush();
      if (result != FileResult::Ok) {
        reset(scan);
        return finish(map(result), StorageOperation::Flush, error(result), started);
      }
      if (fileSize > UINT64_MAX - 2)
        return finish(WriteResult::Failed, StorageOperation::Size, StorageError::Continuity, started);
      fileSize += 2;
      scan.needsSeparator = false;
      if (completingPending) {
        result = publish(scan, fileSize);
        if (result != FileResult::Ok)
          return finish(map(result), StorageOperation::Validate,
              result == FileResult::Unavailable ? StorageError::Unavailable : StorageError::Continuity, started);
        scan.offset = scan.knownSize = scan.rowStart = fileSize;
        std::memcpy(scan.last, expected, rowLength);
        scan.lastLength = rowLength;
        return finish(WriteResult::Accepted, StorageOperation::Flush, StorageError::None, started);
      }
    }
    size_t written = 0;
    result = files_.append(expected, rowLength, written);
    if (result != FileResult::Ok || written != rowLength) {
      if (result == FileResult::Ok) ++shortWrites_;
      reset(scan);
      return finish(map(result), StorageOperation::Append,
          result == FileResult::Ok ? StorageError::ShortWrite : error(result), started);
    }
    result = files_.flush();
    if (result != FileResult::Ok) {
      reset(scan);
      return finish(map(result), StorageOperation::Flush, error(result), started);
    }
    scan.offset = fileSize + rowLength;
    scan.knownSize = scan.offset;
    scan.rowStart = scan.offset;
    scan.rowLength = 0;
    scan.quoted = false;
    std::memcpy(scan.last, expected, rowLength);
    scan.lastLength = rowLength;
    result = publish(scan, fileSize + rowLength);
    if (result != FileResult::Ok)
      return finish(map(result), StorageOperation::Validate,
          result == FileResult::Unavailable ? StorageError::Unavailable : StorageError::Continuity, started);
    return finish(WriteResult::Accepted, StorageOperation::Flush, StorageError::None, started);
  }

  bool recoveryRequired() const {
    return error_ == StorageError::HeaderMismatch || error_ == StorageError::InvalidCsv ||
        error_ == StorageError::AmbiguousTail;
  }
  const char* destination() const { return destination_; }
  StorageOperation lastOperation() const { return operation_; }
  StorageError lastError() const { return error_; }
  uint64_t shortWrites() const { return shortWrites_; }
  uint64_t repairs() const { return repairs_; }
  uint64_t recoveries() const { return recoveries_; }
  uint64_t lastLatencyMicros() const { return lastLatency_; }

 private:
  struct Scan {
    uint64_t generation = UINT64_MAX, knownSize = UINT64_MAX, offset = 0, rowStart = 0;
    size_t rowLength = 0, lastLength = 0;
    bool quoted = false, needsSeparator = false;
    char row[512] = {}, last[512] = {};
  };
  FileResult publish(Scan& s, uint64_t expectedSize) {
    uint64_t token = 0, actual = 0;
    FileResult result = files_.generation(token);
    if (result != FileResult::Ok) return result;
    result = files_.size(actual);
    if (result != FileResult::Ok) return result;
    if (actual != expectedSize || token == s.generation) return FileResult::Failed;
    s.generation = token;
    return FileResult::Ok;
  }
  static void reset(Scan& s) { s = Scan{}; }
  static WriteResult map(FileResult r) {
    return r == FileResult::Unavailable ? WriteResult::Unavailable : WriteResult::Failed;
  }
  static StorageError error(FileResult r) {
    return r == FileResult::Unavailable ? StorageError::Unavailable : StorageError::Io;
  }
  static void remember(Scan& s) {
    std::memcpy(s.last, s.row, s.rowLength);
    s.lastLength = s.rowLength;
    s.rowLength = 0;
    s.quoted = false;
    s.rowStart = s.offset + 1;
  }
  static bool validRow(const char* row, size_t length, bool temperature) {
    if (length >= 2 && row[length - 2] == '\r' && row[length - 1] == '\n') length -= 2;
    if (!length) return false;
    const unsigned expectedFields = temperature ? 6 : 5;
    unsigned fields = 0; size_t pos = 0;
    size_t start[6] = {}, end[6] = {};
    while (pos < length) {
      if (fields == expectedFields) return false;
      start[fields] = pos;
      const bool quoted = row[pos] == '"';
      if ((fields == 0 || (!temperature && fields == 4)) && !quoted) return false;
      if (quoted) {
        ++pos; bool closed = false;
        while (pos < length) {
          if (row[pos] == '"') {
            if (pos + 1 < length && row[pos + 1] == '"') pos += 2;
            else { ++pos; closed = true; break; }
          } else ++pos;
        }
        if (!closed || (pos < length && row[pos] != ',')) return false;
      } else {
        while (pos < length && row[pos] != ',') {
          if (row[pos] == '"' || row[pos] == '\r' || row[pos] == '\n') return false;
          ++pos;
        }
      }
      end[fields] = pos;
      ++fields;
      if (pos < length) {
        // A delimiter starts another field, including an empty trailing field.
        if (fields == expectedFields) return false;
        ++pos;
      } else break;
    }
    if (fields != expectedFields || end[0] - start[0] <= 2) return false;
    for (unsigned field = 1; field <= 2; ++field) {
      if (start[field] == end[field]) return false;
      for (size_t i = start[field]; i < end[field]; ++i)
        if (row[i] < '0' || row[i] > '9') return false;
    }
    auto equals = [&](unsigned field, const char* text) {
      const size_t n = std::strlen(text);
      return end[field] - start[field] == n && std::memcmp(row + start[field], text, n) == 0;
    };
    if (temperature) {
      if (!equals(5, "0") && !equals(5, "1")) return false;
      if (!equals(4, "NORMAL") && !equals(4, "LOW") && !equals(4, "HIGH") &&
          !equals(4, "SENSOR_ERROR")) return false;
      if (equals(5, "0") != equals(4, "SENSOR_ERROR")) return false;
      if ((start[3] == end[3]) != equals(5, "0")) return false;
      if (start[3] != end[3]) {
        size_t i = start[3];
        if (row[i] == '-') ++i;
        const size_t digits = i;
        while (i < end[3] && row[i] >= '0' && row[i] <= '9') ++i;
        if (i == digits || i >= end[3] || row[i++] != '.') return false;
        if (end[3] - i != 2) return false;
        for (; i < end[3]; ++i) if (row[i] < '0' || row[i] > '9') return false;
      }
    } else {
      bool known = false;
      for (int value = static_cast<int>(Event::Boot); value <= static_cast<int>(Event::LogRecordLoss); ++value) {
        if (equals(3, eventName(static_cast<Event>(value)))) { known = true; break; }
      }
      if (!known) return false;
    }
    return true;
  }
  WriteResult finish(WriteResult result, StorageOperation operation, StorageError errorCode, uint64_t started) {
    if (ownsFile_) files_.close();
    ownsFile_ = false;
    operation_ = operation; error_ = errorCode;
    if (result != WriteResult::Accepted && result != WriteResult::InProgress)
      reset(scans_[std::strcmp(destination_, "temperature.csv") == 0 ? 0 : 1]);
    if (result == WriteResult::Accepted && previouslyFailed_) ++recoveries_;
    if (result != WriteResult::InProgress) previouslyFailed_ = result != WriteResult::Accepted;
    if (clock_) lastLatency_ = clock_->micros() - started;
    return result;
  }
  FileStorage& files_;
  size_t budget_;
  const StorageClock* clock_;
  Scan scans_[2];
  const char* destination_ = "";
  StorageOperation operation_ = StorageOperation::None;
  StorageError error_ = StorageError::None;
  uint64_t shortWrites_ = 0, repairs_ = 0, recoveries_ = 0, lastLatency_ = 0;
  bool previouslyFailed_ = false, ownsFile_ = false;
};

} // namespace logging
