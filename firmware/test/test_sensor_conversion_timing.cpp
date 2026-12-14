#include <cassert>
#include <cstdint>
#include <initializer_list>
#include "sensor_conversion_timing.h"
#include "config.h"
#include "logic.h"

// Fake elapsed times are synthetic, not measurements of a DS18B20 or its bus.
static void normalAndBoundaries() {
  for (uint32_t elapsed : {750U, 751U, 900U}) {
    SensorConversionTiming conversion;
    uint32_t time = 1000U;
    unsigned requests = 0;
    auto clock = [&] { return time; };
    assert(!conversion.pending() && !conversion.takeReady(clock));
    assert(conversion.start([&] { ++requests; }, clock));
    assert(conversion.pending() && !conversion.takeReady(clock));
    time = 1749U;
    assert(!conversion.takeReady(clock));
    time = 1000U + elapsed;
    assert(conversion.takeReady(clock));
    assert(!conversion.pending() && !conversion.takeReady(clock));
    assert(requests == 1U);
  }
}

static void delayedDiscoveryAndStaleLoopTime() {
  SensorConversionTiming conversion;
  uint32_t time = 1000U;
  const uint32_t loopTime = time;
  auto clock = [&] { return time; };
  time += 150U; // Rediscovery and resolution setup precede start(), as in main.
  assert(conversion.start([&] { time += 10U; }, clock));
  assert(time == 1160U);
  // The live clock is read again even within the same loop iteration.
  assert(!conversion.takeReady(clock));
  // Show the original defect and a naive fix's stale-clock hazard:
  // anchoring at loopTime permits a read at 1750; using loopTime against a
  // corrected start of 1160 underflows and would permit an immediate read.
  assert(uint32_t(1750U - loopTime) >= SensorConversionTiming::CONVERSION_MS);
  assert(uint32_t(loopTime - time) >= SensorConversionTiming::CONVERSION_MS);
  time = 1750U;
  assert(!conversion.takeReady(clock));
  time = 1909U;
  assert(!conversion.takeReady(clock));
  time = 1910U;
  assert(conversion.takeReady(clock));
}

static void delayedRequestAndInitialAcquisition() {
  SensorConversionTiming conversion; // Initial acquisition starts with no pending work.
  uint32_t time = 2000U;
  auto clock = [&] { return time; };
  assert(!conversion.takeReady(clock));
  assert(conversion.start([&] { time += 1000U; }, clock));
  assert(time == 3000U && !conversion.takeReady(clock));
  time = 3749U;
  assert(!conversion.takeReady(clock));
  time = 3750U;
  assert(conversion.takeReady(clock));
}

static void faultAndFreshRecovery() {
  SensorConversionTiming conversion;
  uint32_t time = 0U;
  unsigned requests = 0, processed = 0;
  bool sensorPresent = true;
  TempState state = TempState::Normal;
  AlertTracker tracker;
  auto clock = [&] { return time; };
  auto request = [&] { ++requests; time += 10U; };
  // This small caller harness models the unchanged fault/read processing in main;
  // production request ordering and readiness/lifecycle use the shared gate.
  auto processIfReady = [&](float reading) {
    if (!conversion.takeReady(clock)) return false;
    ++processed;
    state = classifyTemperature(reading, TEMP_MIN_C, TEMP_MAX_C);
    if (state == TempState::SensorFault) sensorPresent = false;
    return updateAlert(tracker, state, time, ALERT_REPEAT_MS).stateChanged;
  };
  assert(conversion.start(request, clock));
  time = 760U;
  assert(processIfReady(-127.0f));
  assert(!sensorPresent && state == TempState::SensorFault && processed == 1U);
  time = 2000U;
  time += 150U; // Synthetic rediscovery, then the existing 12-bit configuration.
  sensorPresent = true;
  assert(conversion.start(request, clock)); // A new request, not the old scratchpad.
  assert(requests == 2U && time == 2160U);
  assert(!processIfReady(4.0f));
  time = 2750U; // Old timestamp placement would already allow recovery here.
  assert(!processIfReady(4.0f));
  time = 2909U;
  assert(!processIfReady(4.0f));
  assert(state == TempState::SensorFault && processed == 1U);
  time = 2910U;
  assert(processIfReady(4.0f));
  assert(state == TempState::Normal && processed == 2U);
  assert(!processIfReady(4.0f) && processed == 2U);
}

static void rollover() {
  SensorConversionTiming conversion;
  uint32_t time = 0xFFFFFF00U;
  auto clock = [&] { return time; };
  assert(conversion.start([] {}, clock));
  assert(!conversion.takeReady(clock));
  time = 493U;
  assert(!conversion.takeReady(clock));
  time = 494U;
  assert(conversion.takeReady(clock));
  // Request execution can itself cross rollover.
  time = 0xFFFFFFF0U;
  assert(conversion.start([&] { time = uint32_t(time + 32U); }, clock));
  assert(time == 16U && !conversion.takeReady(clock));
  time = 765U;
  assert(!conversion.takeReady(clock));
  time = 766U;
  assert(conversion.takeReady(clock));
}

static void lifecycleAndCadence() {
  SensorConversionTiming conversion;
  uint32_t time = 0U, previousRead = 0U;
  unsigned requests = 0;
  auto clock = [&] { return time; };
  auto request = [&] { ++requests; };
  assert(conversion.start(request, clock));
  time = 100U;
  assert(!conversion.start(request, clock) && requests == 1U);
  time = 750U; // The refused overlap must not move the original start.
  assert(conversion.takeReady(clock));
  assert(!conversion.takeReady(clock));
  time = 1999U;
  assert(uint32_t(time - previousRead) < READ_INTERVAL_MS);
  time = 2000U;
  assert(uint32_t(time - previousRead) >= READ_INTERVAL_MS);
  previousRead = time;
  assert(conversion.start(request, clock));
  time = 2749U;
  assert(!conversion.takeReady(clock));
  time = 2750U;
  assert(conversion.takeReady(clock) && requests == 2U);
  // A late conversion stays pending past the next nominal sampling opportunity.
  time = previousRead + READ_INTERVAL_MS;
  assert(conversion.start([&] { ++requests; time += 2500U; }, clock));
  assert(!conversion.takeReady(clock));
  assert(!conversion.start(request, clock) && requests == 3U);
  time += 749U;
  assert(!conversion.takeReady(clock));
  ++time;
  assert(conversion.takeReady(clock) && !conversion.takeReady(clock));
}

int main() {
  normalAndBoundaries();
  delayedDiscoveryAndStaleLoopTime();
  delayedRequestAndInitialAcquisition();
  faultAndFreshRecovery();
  rollover();
  lifecycleAndCadence();
}
