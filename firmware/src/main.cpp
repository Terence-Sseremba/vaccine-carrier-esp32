#include <Arduino.h>
#include <Wire.h>
#include <OneWire.h>
#include <DallasTemperature.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "config.h"
#include "logic.h"
#include "sms_policy.h"
#include "sim800_uart.h"
#include "logging_coordinator.h"
#include "sensor_conversion_timing.h"
#include "oled_availability.h"
#include <esp_random.h>
#if __has_include("local_sms_config.h")
#include "local_sms_config.h"
#else
#define SMS_RECIPIENT_A ""
#define SMS_RECIPIENT_B ""
#endif
#if defined(SMS_RECIPIENT) && !defined(SMS_RECIPIENT_A)
#define SMS_RECIPIENT_A SMS_RECIPIENT // Existing private configuration remains usable.
#endif
#ifndef SMS_RECIPIENT_A
#define SMS_RECIPIENT_A ""
#endif
#ifndef SMS_RECIPIENT_B
#define SMS_RECIPIENT_B ""
#endif

OneWire oneWire(PIN_ONEWIRE);
DallasTemperature temperatureSensor(&oneWire);
Adafruit_SSD1306 display(OLED_WIDTH, OLED_HEIGHT, &Wire, -1);
OledAvailability oled;
bool oledWireReady = false;
constexpr uint16_t OLED_WIRE_TIMEOUT_MS = 50U; // Preserve the core's default timeout.
constexpr uint8_t OLED_WIRE_INIT_FAILED = 6U; // Local code, not an endTransmission status.
bool sensorPresent = false;
AlertTracker alertTracker;
SmsPolicyTracker smsTracker;
HardwareSerial gsmSerial(2);
Sim800Uart gsmUart(gsmSerial);
SmsTransport smsTransport(SMS_RECIPIENT_A, SMS_RECIPIENT_B);
logging::Coordinator<> logCoordinator;
logging::UnavailableSink logSink; // No physical storage driver in VC-006C1.
uint32_t previousRead = 0;
uint32_t previousStatus = 0;
float lastTemperature = NAN;
TempState lastState = TempState::SensorFault;
bool firstSample = true;
SensorConversionTiming conversion;

void showStatus(float temp, TempState state) {
  if (!oled.canDraw()) return;
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);
  display.setTextSize(1);
  display.setCursor(0, 0);
  display.print("VACCINE");
  display.setCursor(82, 0);
  const char* gsmLabel = smsTransport.statusLabel();
  if (smsTransport.phase() == SmsTransport::Phase::Ready) {
    if (smsTransport.lastOutcome() == SmsOutcome::SUBMITTED) gsmLabel = "ACCEPT";
    else if (smsTransport.lastOutcome() == SmsOutcome::AMBIGUOUS) gsmLabel = "UNCERT";
    else if (smsTransport.lastOutcome() == SmsOutcome::REJECTED) gsmLabel = "FAIL";
  }
  display.print(gsmLabel);
  display.setTextSize(2);
  display.setCursor(0, 8);
  if (state == TempState::SensorFault) display.println("--.- C");
  else { display.print(temp, 1); display.println(" C"); }
  display.setTextSize(1);
  display.setCursor(0, 24);
  display.println(stateText(state));
  display.display();
}

uint8_t probeOled() {
  if (!oledWireReady) {
    oledWireReady = Wire.begin(PIN_I2C_SDA, PIN_I2C_SCL);
    Wire.setTimeOut(OLED_WIRE_TIMEOUT_MS);
    if (!oledWireReady) return OLED_WIRE_INIT_FAILED;
  }
  // Address-only probe with STOP. Core locks can still wait; this is not a
  // measured whole-call latency bound, nor evidence of successful rendering.
  Wire.beginTransmission(OLED_I2C_ADDRESS);
  return Wire.endTransmission(true);
}

bool serviceOled() {
  const bool changed = oled.service(
      [] { return static_cast<uint32_t>(millis()); }, probeOled,
      [] { return display.begin(SSD1306_SWITCHCAPVCC, OLED_I2C_ADDRESS, false, false); });
  // Wire is already configured. Repeated begin() reuses the library framebuffer;
  // SSD1306 command/data transfer errors themselves are not exposed by its API.
  if (changed) {
    switch (oled.state()) {
      case OledAvailability::State::Ready:
        Serial.println("OLED address ACK; library initialized. Rendering unverified.");
        break;
      case OledAvailability::State::InitFailed:
        Serial.println("OLED library initialization failed after address ACK; retry in 5 s.");
        break;
      case OledAvailability::State::Unavailable:
        if (oled.probeStatus() == OLED_WIRE_INIT_FAILED)
          Serial.println("OLED unavailable: Wire initialization failed; retry in 5 s.");
        else {
          Serial.print("OLED unavailable: I2C probe status="); Serial.print(oled.probeStatus());
          Serial.println(" (0=ACK, 2=NACK, 4=other error, 5=timeout); retry in 5 s.");
        }
        break;
      case OledAvailability::State::Unknown: break;
    }
  }
  return changed && oled.canDraw();
}

// Local state-change diagnostics. SMS policy events below are not transmissions.
void recordEvent(TempState state, float temp) {
  Serial.print("EVENT: ");
  Serial.print(stateText(state));
  Serial.print(" temperatureC=");
  Serial.println(temp);
}

const char* smsEventText(SmsEventKind kind) {
  switch (kind) {
    case SmsEventKind::AbnormalTransition: return "ABNORMAL TRANSITION";
    case SmsEventKind::AbnormalReminder: return "ABNORMAL REMINDER";
    case SmsEventKind::Recovery: return "RECOVERY";
    case SmsEventKind::None: return "NONE";
  }
  return "UNKNOWN";
}

const char* smsOutcomeText(SmsOutcome outcome) {
  switch (outcome) {
    case SmsOutcome::NOT_ATTEMPTED: return "NOT_ATTEMPTED";
    case SmsOutcome::IN_PROGRESS: return "IN_PROGRESS";
    case SmsOutcome::SUBMITTED: return "SUBMITTED (MODEM ACK ONLY)";
    case SmsOutcome::REJECTED: return "REJECTED";
    case SmsOutcome::AMBIGUOUS: return "AMBIGUOUS (NO AUTO RETRY)";
    case SmsOutcome::DEFERRED: return "DEFERRED";
    case SmsOutcome::EXPIRED: return "EXPIRED";
  }
  return "UNKNOWN";
}

void setup() {
  Serial.begin(115200);
  char bootId[logging::BOOT_CAPACITY];
  // Best effort only: no persistent identity or guaranteed entropy across resets.
  snprintf(bootId, sizeof bootId, "boot-%08lx-%08lx",
      static_cast<unsigned long>(esp_random()), static_cast<unsigned long>(esp_random()));
  if (!logCoordinator.begin(bootId, static_cast<uint32_t>(millis())))
    Serial.println("LOG initialization rejected.");
  serviceOled(); // No application-level abort on OLED failure; setup continues.
  temperatureSensor.begin();
  temperatureSensor.setWaitForConversion(false);
  sensorPresent = temperatureSensor.getDeviceCount() > 0;
  if (sensorPresent) temperatureSensor.setResolution(12);
  if (smsTransport.enabled()) gsmUart.begin(GSM_UART_BAUD, PIN_GSM_RX, PIN_GSM_TX);
  else Serial.println("SMS disabled: both local recipients are missing or invalid.");
  if (!sensorPresent) Serial.println("No DS18B20 found; SENSOR ERROR state expected.");
  Serial.println("Vaccine Carrier ESP32 DEMO: local monitoring and SIM800L transport");
  Serial.println("NOT for use with real vaccines. 2-8 C range is configurable.");
}

void processSample(float temperature, uint32_t now) {
  lastTemperature = temperature;
  const TempState state = classifyTemperature(temperature, TEMP_MIN_C, TEMP_MAX_C);
  lastState = state;
  const AlertDecision alert = updateAlert(alertTracker, state, now, ALERT_REPEAT_MS);
  const SmsEvent smsEvent = updateSmsPolicy(smsTracker, state, now, SMS_REPEAT_MS);
  if (alert.stateChanged) {
    Serial.print("STATE CHANGE: "); Serial.println(stateText(state));
    recordEvent(state, temperature);
  }
  if (alert.reminderDue) {
    Serial.print("ALARM REMINDER: "); Serial.println(stateText(state));
  }
  if (smsEvent.kind != SmsEventKind::None) {
    Serial.print("SMS EVENT GENERATED: "); Serial.print(smsEventText(smsEvent.kind));
    Serial.print(" state="); Serial.println(stateText(smsEvent.state));
  }
  const uint32_t beforeFull = smsTransport.droppedFull();
  const uint32_t beforeQueued = smsTransport.queued();
  smsTransport.onSample(state, smsEvent, now, gsmUart);
  if (smsTransport.queued() > beforeQueued) {
    Serial.print("SMS EVENT QUEUED: count="); Serial.println(smsTransport.queued());
  }
  if (smsTransport.droppedFull() != beforeFull)
    Serial.println("SMS QUEUE OVERFLOW: oldest event evicted.");
  showStatus(temperature, state);
  logCoordinator.sample(temperature, state, alert, smsEvent, now);
}

void loop() {
  const uint32_t now = static_cast<uint32_t>(millis());
  const uint32_t priorOutcomeId[] = {smsTransport.recipientOutcomeId(0), smsTransport.recipientOutcomeId(1)};
  const SmsOutcome priorOutcome[] = {smsTransport.recipientOutcome(0), smsTransport.recipientOutcome(1)};
  const uint32_t priorStale = smsTransport.droppedStale();
  const uint32_t priorObsolete = smsTransport.droppedObsolete();
  const uint32_t priorReconnects = smsTransport.reconnects();
  const uint32_t priorAttempts = smsTransport.totalAttempts();
  const uint32_t priorTextFailures = smsTransport.textModeFailures();
  const uint32_t priorParserOverflows = smsTransport.parserOverflows();
  if (smsTransport.enabled()) gsmUart.service(smsTransport, now);

  if (!conversion.pending() && (firstSample || uint32_t(now - previousRead) >= READ_INTERVAL_MS)) {
    firstSample = false;
    previousRead = now;
    if (!sensorPresent) {
      temperatureSensor.begin();
      sensorPresent = temperatureSensor.getDeviceCount() > 0;
      if (sensorPresent) temperatureSensor.setResolution(12);
    }
    if (sensorPresent) {
      conversion.start(
          [] { temperatureSensor.requestTemperatures(); }, // Asynchronous after setup.
          [] { return static_cast<uint32_t>(millis()); });
    } else {
      processSample(NAN, now);
    }
  }
  if (conversion.takeReady([] { return static_cast<uint32_t>(millis()); })) {
    const float temperature = temperatureSensor.getTempCByIndex(0);
    if (classifyTemperature(temperature, TEMP_MIN_C, TEMP_MAX_C) == TempState::SensorFault)
      sensorPresent = false; // Rescan before the next fresh conversion.
    processSample(temperature, now);
  }

  if (smsTransport.enabled()) {
    smsTransport.tick(now, gsmUart);
    gsmUart.service(smsTransport, now);
  }
  if (smsTransport.reconnects() != priorReconnects)
    Serial.println("GSM READY: awaiting fresh temperature sample.");
  if (smsTransport.textModeFailures() != priorTextFailures)
    Serial.println("GSM CONFIG REJECTED: text mode unavailable.");
  if (smsTransport.parserOverflows() != priorParserOverflows)
    Serial.println("GSM RESPONSE OVERFLOW: oversized line ignored.");
  if (smsTransport.droppedStale() != priorStale)
    Serial.println("SMS EVENT EXPIRED: old queued event discarded.");
  if (smsTransport.droppedObsolete() != priorObsolete)
    Serial.println("SMS EVENT DEFERRED: obsolete queued state discarded.");
  if (smsTransport.totalAttempts() != priorAttempts) {
    Serial.print("SMS ATTEMPT: slot="); Serial.print(SmsTransport::recipientLabel(smsTransport.lastRecipient()));
    Serial.print(" event="); Serial.print(smsTransport.lastAttemptEventId());
    Serial.print(" attempt="); Serial.println(smsTransport.lastAttemptNumber());
  }
  for (uint8_t slot = 0; slot < 2; ++slot) {
    if (smsTransport.recipientOutcomeId(slot) == priorOutcomeId[slot] &&
        smsTransport.recipientOutcome(slot) == priorOutcome[slot]) continue;
    Serial.print("SMS OUTCOME: slot="); Serial.print(SmsTransport::recipientLabel(slot));
    Serial.print(" event="); Serial.print(smsTransport.recipientOutcomeId(slot));
    Serial.print(" result="); Serial.print(smsOutcomeText(smsTransport.recipientOutcome(slot)));
    if (smsTransport.lastCmsError() >= 0 && slot == smsTransport.lastRecipient()) {
      Serial.print(" CMS="); Serial.print(smsTransport.lastCmsError());
    }
    Serial.println();
  }
  logCoordinator.observeSms(logging::SmsSnapshot::read(smsTransport, 0), now);
  logCoordinator.observeSms(logging::SmsSnapshot::read(smsTransport, 1), now);
  logCoordinator.service(logSink, static_cast<uint32_t>(millis()));
  if (uint32_t(now - previousStatus) >= STATUS_INTERVAL_MS) {
    previousStatus = now;
    Serial.print("STATUS: "); Serial.print(stateText(lastState));
    Serial.print(" T="); Serial.print(lastTemperature);
    Serial.print(" GSM="); Serial.print(smsTransport.statusLabel());
    Serial.print(" queued="); Serial.println(smsTransport.queued());
    char logLine[384]; // Fixed workspace avoids Print::printf's long-line allocation.
    const int logLength = snprintf(logLine, sizeof logLine,
        "LOG q=%u lost=%llu rejected=%llu invalid=%llu format=%llu storage=%s accepted=%llu failed=%llu unavailable=%llu\n",
        static_cast<unsigned>(logCoordinator.queued()),
        static_cast<unsigned long long>(logCoordinator.dropped()),
        static_cast<unsigned long long>(logCoordinator.rejectedQueue()),
        static_cast<unsigned long long>(logCoordinator.rejectedConstruction()),
        static_cast<unsigned long long>(logCoordinator.formatFailures()), logCoordinator.healthText(),
        static_cast<unsigned long long>(logCoordinator.accepted()),
        static_cast<unsigned long long>(logCoordinator.failed()),
        static_cast<unsigned long long>(logCoordinator.unavailable()));
    if (logLength >= 0 && static_cast<size_t>(logLength) < sizeof logLine)
      Serial.write(reinterpret_cast<const uint8_t*>(logLine), static_cast<size_t>(logLength));
    else Serial.println("LOG diagnostic formatting failed.");
  }
  // Service display health after monitoring/modem/logging. A recovered display
  // redraws the latest completed sample; normal sample-driven layout is unchanged.
  if (serviceOled()) showStatus(lastTemperature, lastState);
}
