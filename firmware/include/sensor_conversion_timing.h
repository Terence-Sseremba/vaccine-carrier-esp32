#pragma once
#include <stdint.h>

// Narrow acquisition gate shared by firmware and deterministic host tests.
// Clock must read the live 32-bit uptime, never a cached loop timestamp.
class SensorConversionTiming {
 public:
  static constexpr uint32_t CONVERSION_MS = 750U; // Existing 12-bit interval.

  bool pending() const { return pending_; }

  template<class Request, class Clock>
  bool start(Request request, Clock clock) {
    if (pending_) return false; // Never overlap or restart a pending conversion.
    request();
    started_ = static_cast<uint32_t>(clock()); // After all request execution time.
    pending_ = true;
    return true;
  }

  // Consume readiness once. A fresh clock read also avoids unsigned underflow
  // from comparing a pre-request loop timestamp with the newer start time.
  template<class Clock>
  bool takeReady(Clock clock) {
    if (!pending_ || uint32_t(static_cast<uint32_t>(clock()) - started_) < CONVERSION_MS)
      return false;
    pending_ = false;
    return true;
  }

 private:
  uint32_t started_ = 0;
  bool pending_ = false;
};
