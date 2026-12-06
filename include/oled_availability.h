#pragma once
#include <stdint.h>

// Address/init evidence only: Ready never promises successful panel rendering.
// One caller, with a live uint32_t uptime clock. Hardware calls remain external.
class OledAvailability {
 public:
  enum class State { Unknown, Unavailable, InitFailed, Ready };
  static constexpr uint32_t CHECK_INTERVAL_MS = 5000U;
  State state() const { return state_; }
  bool canDraw() const { return state_ == State::Ready; }
  uint8_t probeStatus() const { return probeStatus_; }

  // At most one probe/init attempt per opportunity; no waiting or catch-up loop.
  // Probe returns 0 for ACK. Init is never called without that evidence.
  // Return true only for a new diagnostic state or changed probe failure code.
  template<class Clock, class Probe, class Init>
  bool service(Clock clock, Probe probe, Init initialize) {
    const uint32_t now = static_cast<uint32_t>(clock());
    if (checked_ && uint32_t(now - lastCheck_) < CHECK_INTERVAL_MS) return false;
    const State before = state_;
    const uint8_t beforeStatus = probeStatus_;
    probeStatus_ = probe();
    if (probeStatus_ != 0) state_ = State::Unavailable;
    else if (state_ != State::Ready)
      state_ = initialize() ? State::Ready : State::InitFailed;
    // Retry spacing starts after synchronous hardware calls return.
    lastCheck_ = static_cast<uint32_t>(clock());
    checked_ = true;
    return state_ != before || probeStatus_ != beforeStatus;
  }

 private:
  State state_ = State::Unknown;
  uint8_t probeStatus_ = 0;
  uint32_t lastCheck_ = 0;
  bool checked_ = false;
};
