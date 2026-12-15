#include <cassert>
#include <cstdint>
#include "oled_availability.h"
#include "logic.h"
#include "sms_policy.h"
#include "logging_coordinator.h"

// Synthetic clock/ACK/init results exercise production's shared state policy.
// They do not execute Wire, SSD1306, or Arduino setup()/loop().
struct Caller {
  OledAvailability oled;
  uint32_t now = 0, probeDelay = 0, initDelay = 0;
  uint8_t status = 0;
  bool initOk = true;
  unsigned probes = 0, inits = 0, notifications = 0;
  bool service() {
    const bool changed = oled.service([&] { return now; }, [&] {
      ++probes; now = uint32_t(now + probeDelay); return status;
    }, [&] {
      ++inits; now = uint32_t(now + initDelay); return initOk;
    });
    if (changed) ++notifications;
    return changed;
  }
};

static void startup() {
  Caller ready;
  assert(!ready.oled.canDraw() && ready.oled.state() == OledAvailability::State::Unknown);
  assert(ready.service() && ready.oled.canDraw());
  assert(ready.probes == 1 && ready.inits == 1 && ready.notifications == 1);
  Caller absent; absent.status = 2;
  assert(absent.service() && !absent.oled.canDraw());
  assert(absent.oled.state() == OledAvailability::State::Unavailable);
  assert(absent.oled.probeStatus() == 2 && absent.inits == 0);
  Caller failed; failed.initOk = false;
  assert(failed.service() && !failed.oled.canDraw());
  assert(failed.oled.state() == OledAvailability::State::InitFailed);
  assert(failed.oled.probeStatus() == 0 && failed.inits == 1);
  Caller busFailed; busFailed.status = 6;
  assert(busFailed.service() && busFailed.inits == 0);
}

static void retryBoundaries() {
  Caller c; c.status = 2; assert(c.service());
  for (uint32_t t = 0; t < OledAvailability::CHECK_INTERVAL_MS; ++t) {
    c.now = t; assert(!c.service());
  }
  assert(c.probes == 1 && c.inits == 0 && c.notifications == 1);
  c.now = 5000; assert(!c.service()); // Repeated failure, no duplicate diagnostic.
  assert(c.probes == 2 && c.notifications == 1);
  c.now = 10001; assert(!c.service()); // After the next interval.
  assert(c.probes == 3);
  c.now = 50000; assert(!c.service()); // One attempt after a long gap, no catch-up.
  assert(c.probes == 4);
  assert(!c.service() && c.probes == 4);
  Caller initialized; initialized.initOk = false; assert(initialized.service());
  initialized.now = 4999; assert(!initialized.service() && initialized.inits == 1);
  initialized.now = 5000; assert(!initialized.service() && initialized.inits == 2);
  initialized.now = 10001; assert(!initialized.service() && initialized.inits == 3);
  assert(initialized.notifications == 1);
}

static void transitions() {
  Caller c; c.status = 2; assert(c.service());
  c.status = 0; c.now = 4999;
  assert(!c.service() && !c.oled.canDraw() && c.inits == 0);
  c.now = 5000; assert(c.service() && c.oled.canDraw());
  assert(c.inits == 1 && c.notifications == 2);
  c.now = 10000; assert(!c.service() && c.inits == 1); // No healthy reinitialization.
  c.status = 5; c.now = 15000;
  assert(c.service() && !c.oled.canDraw() && c.oled.probeStatus() == 5);
  c.now = 20000; assert(!c.service());
  c.status = 4; c.now = 25000; assert(c.service()); // Changed error is visible.
  c.status = 0; c.initOk = false; c.now = 30000;
  assert(c.service() && c.oled.state() == OledAvailability::State::InitFailed);
  c.now = 35000; assert(!c.service());
  c.initOk = true; c.now = 40000; assert(c.service() && c.oled.canDraw());
  const unsigned notifications = c.notifications, inits = c.inits;
  c.now = 45000; assert(!c.service());
  assert(c.notifications == notifications && c.inits == inits);
}

static void clockAndRollover() {
  Caller c; c.now = 0xFFFFFF00U; c.status = 2; assert(c.service());
  c.now = 4743U; assert(!c.service() && c.probes == 1); // Elapsed 4999.
  c.now = 4744U; assert(!c.service() && c.probes == 2); // Elapsed 5000.
  Caller slow; slow.probeDelay = 50; slow.initDelay = 75;
  assert(slow.service() && slow.now == 125);
  assert(!slow.service() && slow.probes == 1); // Fresh completion anchor.
  slow.now = 5000; assert(!slow.service() && slow.probes == 1);
  slow.now = 5124; assert(!slow.service());
  slow.now = 5125; assert(!slow.service() && slow.probes == 2 && slow.inits == 1);
  Caller across; across.now = 0xFFFFFFF0U; across.probeDelay = 32; across.status = 2;
  assert(across.service() && across.now == 16U);
  across.now = 5015; assert(!across.service() && across.probes == 1);
  across.now = 5016; assert(!across.service() && across.probes == 2);
}

static void monitoringContinues() {
  Caller c; c.status = 2;
  AlertTracker alert; SmsPolicyTracker sms;
  logging::Coordinator<> logs; logging::UnavailableSink sink;
  assert(logs.begin("oled-host-model", 0));
  unsigned samples = 0, modemServices = 0, loggingServices = 0, draws = 0;
  for (unsigned i = 0; i < 12; ++i) {
    c.now = i * 2000U;
    if (i == 5) c.status = 0;
    if (i == 9) c.status = 2;
    c.service();
    const float temperature = i == 2 ? -127.0f : (i == 3 ? 9.0f : 4.0f);
    const auto state = classifyTemperature(temperature);
    const auto a = updateAlert(alert, state, c.now, 60000U);
    const auto s = updateSmsPolicy(sms, state, c.now, 300000U);
    ++samples; ++modemServices; // Model reachability, not actual UART servicing.
    logs.sample(temperature, state, a, s, c.now);
    logs.service(sink, c.now); ++loggingServices;
    if (c.oled.canDraw()) ++draws;
  }
  assert(samples == 12 && modemServices == 12 && loggingServices == 12);
  assert(draws > 0 && draws < samples && logs.queued() > 0);
  assert(!c.oled.canDraw() && c.inits == 1);
}

int main() {
  startup();
  retryBoundaries();
  transitions();
  clockAndRollover();
  monitoringContinues();
}
