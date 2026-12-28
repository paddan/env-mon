#include "BoardConfig.h"
#include <Arduino.h>
#include <battery.h>
#include <bme280.h>
#include <driver/rtc_io.h>
#include <esp_log.h>
#include <esp_sleep.h>
#include <report_policy.h>
#include <zigbee_env_monitor.h>

namespace {
constexpr char TAG[] = "envmon-main";
constexpr uint32_t FACTORY_RESET_HOLD_MS = 3000UL;
constexpr uint32_t JOIN_STATUS_LOG_INTERVAL_MS = 5000UL;
constexpr uint32_t ZIGBEE_START_TIMEOUT_MS = 120000UL;
constexpr uint32_t USB_DISCONNECT_DEBOUNCE_MS = 10000UL;
constexpr float PRESSURE_MIN_HPA = 300.0f;
constexpr float PRESSURE_MAX_HPA = 1100.0f;
constexpr float TEMPERATURE_MIN_C = -40.0f;
constexpr float TEMPERATURE_MAX_C = 85.0f;

#if MONITOR_MEASURE_INTERVAL_S < 1
#error "MONITOR_MEASURE_INTERVAL_S must be >= 1"
#endif
#if MONITOR_USB_MEASURE_INTERVAL_S < 1
#error "MONITOR_USB_MEASURE_INTERVAL_S must be >= 1"
#endif
constexpr uint32_t MEASURE_INTERVAL_S = MONITOR_MEASURE_INTERVAL_S;
constexpr uint32_t USB_MEASURE_INTERVAL_S = MONITOR_USB_MEASURE_INTERVAL_S;
constexpr uint32_t FIRST_JOIN_AWAKE_S = MONITOR_FIRST_JOIN_AWAKE_S;

constexpr ReportPolicyConfig REPORT_POLICY = {
    .measureIntervalS = MONITOR_MEASURE_INTERVAL_S,
    .minReportIntervalS = MONITOR_REPORT_MIN_INTERVAL_S,
    .heartbeatIntervalS = MONITOR_REPORT_HEARTBEAT_S,
    .diagnosticsIntervalS = MONITOR_DIAGNOSTICS_INTERVAL_S,
    .maxRetryIntervalS = MONITOR_RETRY_MAX_INTERVAL_S,
    .temperatureDeltaC = MONITOR_REPORT_TEMP_DELTA_C,
    .humidityDeltaPct = MONITOR_REPORT_HUMIDITY_DELTA_PCT,
    .pressureDeltaHpa = MONITOR_REPORT_PRESSURE_DELTA_HPA,
};

constexpr ZigbeeReportingConfig ZIGBEE_REPORTING_CONFIG = {
    .sensorEndpoint = 10,
    .pressureEndpoint = 11,
    .rssiEndpoint = 12,
    .txPowerEndpoint = 13,
    .reportMinIntervalS = 10,
    .reportMaxIntervalS = MONITOR_REPORT_HEARTBEAT_S,
    .reportTempDeltaC = 0.2f,
    .reportHumidityDeltaPct = 1.0f,
    .reportPressureDeltaHpa = 1,
    .reportRssiDeltaDbm = 1.0f,
    .reportTxPowerDeltaDbm = 1.0f,
    .manufacturer = "JPL Design",
    .model = "EnvMon",
};

constexpr ZigbeeJoinConfig ZIGBEE_JOIN_CONFIG = {
    .zigbeeStartTimeoutMs = ZIGBEE_START_TIMEOUT_MS,
    .rejoinTimeoutMs = MONITOR_ZIGBEE_REJOIN_TIMEOUT_MS,
    .joinStatusLogIntervalMs = JOIN_STATUS_LOG_INTERVAL_MS,
};

ZigbeeEnvMonitor zigbeeMonitor(ZIGBEE_REPORTING_CONFIG, ZIGBEE_JOIN_CONFIG);
Bme280Sensor climateSensor;

bool resetPinArmed = false;
uint32_t resetPressStartedMs = 0;
RTC_DATA_ATTR ReportState reportState = {};
RTC_DATA_ATTR uint32_t rtcStateVersion = 0;
bool consoleStarted = false;
bool activeModeEnabled = false;
uint32_t lastActiveMeasurementMs = 0;
uint32_t lastStayAwakeMs = 0;

void flushLogs() {
    if (consoleStarted && static_cast<bool>(Serial)) {
        Serial.flush();
    }
}

bool isResetPressed() {
#if MONITOR_RESET_ACTIVE_HIGH
    return digitalRead(MONITOR_RESET_PIN) == HIGH;
#else
    return digitalRead(MONITOR_RESET_PIN) == LOW;
#endif
}

// True while a USB host is sending frames, even if no program has opened the serial port. A charger or power bank
// sends none and cannot be detected.
bool isUsbHostConnected() {
    return HWCDC::isPlugged();
}

bool shouldStayAwake() {
#if MONITOR_DISABLE_DEEP_SLEEP
    return true;
#else
    return isUsbHostConnected();
#endif
}

bool resetButtonHeldForFactoryReset() {
    if (!resetPinArmed) {
        if (!isResetPressed()) {
            resetPinArmed = true;
        }
        return false;
    }

    if (!isResetPressed()) {
        resetPressStartedMs = 0;
        return false;
    }

    if (resetPressStartedMs == 0) {
        resetPressStartedMs = millis();
        return false;
    }

    if ((millis() - resetPressStartedMs) >= FACTORY_RESET_HOLD_MS) {
        return true;
    }

    return false;
}

void restartZigbeeJoin(const char *reason) {
    ESP_LOGW(TAG, "%s", reason);
    if (zigbeeMonitor.isStarted()) {
        zigbeeMonitor.factoryResetNetwork();
    }
    flushLogs();
    delay(100);
    ESP.restart();
}

void keepAwakeForInitialInterview() {
    if (FIRST_JOIN_AWAKE_S == 0) {
        return;
    }

    const uint32_t awakeMs = FIRST_JOIN_AWAKE_S * 1000UL;
    const uint32_t awakeStartMs = millis();
    uint32_t lastLogElapsedMs = 0;

    ESP_LOGI(TAG, "Keeping device awake for %u seconds so Home Assistant can finish Zigbee interview",
             FIRST_JOIN_AWAKE_S);

    while ((millis() - awakeStartMs) < awakeMs) {
        if (resetButtonHeldForFactoryReset()) {
            restartZigbeeJoin("Reset button held during initial interview window; restarting Zigbee join");
        }

        const uint32_t elapsedMs = millis() - awakeStartMs;
        if ((elapsedMs - lastLogElapsedMs) >= 10000UL) {
            const uint32_t remainingMs = awakeMs - elapsedMs;
            ESP_LOGI(TAG, "Initial interview window still open for %lu seconds",
                     static_cast<unsigned long>((remainingMs + 999UL) / 1000UL));
            lastLogElapsedMs = elapsedMs;
        }
        delay(250);
    }
}

void configureResetPin() {
#if MONITOR_BUTTON_WAKEUP
    // The pad is latched as an LP GPIO with its pull resistor during deep sleep; hand it back to the GPIO matrix.
    rtc_gpio_hold_dis(MONITOR_RESET_PIN);
    rtc_gpio_deinit(MONITOR_RESET_PIN);
#endif
#if MONITOR_RESET_ACTIVE_HIGH
    pinMode(MONITOR_RESET_PIN, INPUT_PULLDOWN);
#else
    pinMode(MONITOR_RESET_PIN, INPUT_PULLUP);
#endif
}

void enableButtonWakeup() {
#if MONITOR_BUTTON_WAKEUP
    // A pressed or shorted button would wake the device again immediately, so leave it out of this sleep cycle.
    if (isResetPressed()) {
        ESP_LOGW(TAG, "Reset button is active; not using it as a wakeup source");
        return;
    }

    rtc_gpio_init(MONITOR_RESET_PIN);
    rtc_gpio_set_direction(MONITOR_RESET_PIN, RTC_GPIO_MODE_INPUT_ONLY);
#if MONITOR_RESET_ACTIVE_HIGH
    rtc_gpio_pullup_dis(MONITOR_RESET_PIN);
    rtc_gpio_pulldown_en(MONITOR_RESET_PIN);
    constexpr esp_sleep_ext1_wakeup_mode_t mode = ESP_EXT1_WAKEUP_ANY_HIGH;
#else
    rtc_gpio_pulldown_dis(MONITOR_RESET_PIN);
    rtc_gpio_pullup_en(MONITOR_RESET_PIN);
    constexpr esp_sleep_ext1_wakeup_mode_t mode = ESP_EXT1_WAKEUP_ANY_LOW;
#endif
    const esp_err_t err = esp_sleep_enable_ext1_wakeup(1ULL << MONITOR_RESET_PIN, mode);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure button wakeup (%d)", static_cast<int>(err));
    }
#endif
}

// Used after a button wakeup, where the press itself is what started the device.
bool isButtonStillHeldAfterWakeup() {
    const uint32_t startMs = millis();
    while (isResetPressed()) {
        if ((millis() - startMs) >= FACTORY_RESET_HOLD_MS) {
            return true;
        }
        delay(20);
    }
    return false;
}

void enterDeepSleep(uint32_t sleepS) {
    ESP_LOGI(TAG, "Entering deep sleep for %lu seconds", static_cast<unsigned long>(sleepS));
    flushLogs();
    addElapsedTime(reportState, sleepS + millis() / 1000UL);
    enableButtonWakeup();
    const esp_err_t wakeupErr = esp_sleep_enable_timer_wakeup(static_cast<uint64_t>(sleepS) * 1000000ULL);
    if (wakeupErr != ESP_OK) {
        ESP_LOGE(TAG, "Failed to configure timer wakeup (%d), restarting", static_cast<int>(wakeupErr));
        flushLogs();
        ESP.restart();
    }

    esp_deep_sleep_start();
}

// Only call this after the radio has been started: the active mode in loop() publishes but never starts Zigbee.
void stayAwakeOrSleep(uint32_t sleepS) {
    if (!shouldStayAwake()) {
        enterDeepSleep(sleepS);
        return;
    }

    ESP_LOGI(TAG, "USB connected or deep sleep disabled; continuing periodic measurements");
    flushLogs();
    activeModeEnabled = true;
    lastActiveMeasurementMs = millis();
    lastStayAwakeMs = lastActiveMeasurementMs;
}

bool measureClimate(ClimateSample &sample) {
    if (!climateSensor.measure()) {
        return false;
    }
    sample = {climateSensor.temperature, climateSensor.humidity, climateSensor.pressure};
    ESP_LOGI(TAG, "Measurement: temp=%.2f C, humidity=%.2f %%, pressure=%.1f hPa", sample.temperatureC,
             sample.humidityPct, sample.pressureHpa);

    if (sample.temperatureC < TEMPERATURE_MIN_C || sample.temperatureC > TEMPERATURE_MAX_C ||
        sample.pressureHpa < PRESSURE_MIN_HPA || sample.pressureHpa > PRESSURE_MAX_HPA) {
        ESP_LOGE(TAG, "BME280 reading out of physical range; discarding");
        return false;
    }
    return true;
}

void publishAndRecord(const ClimateSample &sample, float batteryVoltage, bool includeDiagnostics) {
    if (zigbeeMonitor.publishMeasurement(sample, batteryVoltage, includeDiagnostics)) {
        recordReportSuccess(reportState, sample, includeDiagnostics);
    } else {
        recordReportFailure(reportState);
    }
}

// Starts the radio, sends one report and returns how long to sleep afterwards.
uint32_t runZigbeeCycle(bool eraseNetwork, bool sampleValid, ClimateSample sample, bool includeDiagnostics) {
    // Read before the radio starts, while the battery is not loaded.
    const float batteryVoltage = readBatteryVoltage(MONITOR_BATTERY_PIN);

    zigbeeMonitor.addAndConfigureEndpoints();
    if (!zigbeeMonitor.beginEndDevice(eraseNetwork)) {
        ESP_LOGW(TAG, "Zigbee could not reach its network");
        recordReportFailure(reportState);
        return nextSleepSeconds(reportState, REPORT_POLICY);
    }

    if (!zigbeeMonitor.waitForNetworkJoin(resetButtonHeldForFactoryReset)) {
        recordReportFailure(reportState);
        return zigbeeMonitor.isPairing() ? MONITOR_UNPAIRED_SLEEP_S : nextSleepSeconds(reportState, REPORT_POLICY);
    }

    if (zigbeeMonitor.isPairing()) {
        // Bindings are created during the interview, so reports sent before it has finished would be lost.
        if (!shouldStayAwake()) {
            keepAwakeForInitialInterview();
        }
        sampleValid = measureClimate(sample);
    }

    if (sampleValid) {
        publishAndRecord(sample, batteryVoltage, includeDiagnostics);
    }
    return nextSleepSeconds(reportState, REPORT_POLICY);
}
} // namespace

void setup() {
    const esp_sleep_wakeup_cause_t wakeupCause = esp_sleep_get_wakeup_cause();
    const bool timerWakeup = wakeupCause == ESP_SLEEP_WAKEUP_TIMER;

    // The console costs more awake time than a whole measurement, so only start it when someone may be watching.
    if (!timerWakeup || CORE_DEBUG_LEVEL >= ARDUHAL_LOG_LEVEL_INFO) {
        Serial.begin(115200);
        delay(200);
        Serial.setDebugOutput(true);
        consoleStarted = true;
    }

    // Invalidate RTC-persisted state when MONITOR_FIRMWARE_VERSION is bumped after a firmware update.
    // RTC RAM survives deep sleep but is not cleared by OTA flashing, so learned TX power and the last
    // reported values can carry stale data across incompatible firmware changes.
    if (rtcStateVersion != static_cast<uint32_t>(MONITOR_FIRMWARE_VERSION)) {
        ESP_LOGI(TAG, "Firmware version changed (rtcVer=%lu → fwVer=%lu); resetting persistent RTC state",
                 static_cast<unsigned long>(rtcStateVersion), static_cast<unsigned long>(MONITOR_FIRMWARE_VERSION));
        reportState = {};
        ZigbeeEnvMonitor::resetAdaptiveTxPowerRtcState();
        rtcStateVersion = static_cast<uint32_t>(MONITOR_FIRMWARE_VERSION);
    }

    configureResetPin();
    const bool eraseNetwork = wakeupCause == ESP_SLEEP_WAKEUP_EXT1 && isButtonStillHeldAfterWakeup();
    if (eraseNetwork) {
        ESP_LOGW(TAG, "Reset button held; forgetting the Zigbee network and pairing again");
        reportState = {};
        ZigbeeEnvMonitor::resetAdaptiveTxPowerRtcState();
    }

    ClimateSample sample = {};
    const bool sampleValid = measureClimate(sample);

    // Power-on and button presses always report. A timer wakeup only starts the radio when there is news.
    if (timerWakeup && (!sampleValid || !isReportDue(reportState, sample, REPORT_POLICY))) {
        enterDeepSleep(nextSleepSeconds(reportState, REPORT_POLICY));
        return;
    }

    const bool includeDiagnostics = !timerWakeup || isDiagnosticsDue(reportState, REPORT_POLICY);
    stayAwakeOrSleep(runZigbeeCycle(eraseNetwork, sampleValid, sample, includeDiagnostics));
}

void loop() {
    if (activeModeEnabled) {
        if (resetButtonHeldForFactoryReset()) {
            restartZigbeeJoin("Reset button held while running; restarting Zigbee join");
        }

        const uint32_t now = millis();
        // Staying awake after the cable has been pulled would empty the battery within a day.
        if (shouldStayAwake()) {
            lastStayAwakeMs = now;
        } else if ((now - lastStayAwakeMs) >= USB_DISCONNECT_DEBOUNCE_MS) {
            activeModeEnabled = false;
            enterDeepSleep(nextSleepSeconds(reportState, REPORT_POLICY));
            return;
        }

        const uint32_t intervalS = isUsbHostConnected() ? USB_MEASURE_INTERVAL_S : MEASURE_INTERVAL_S;
        if ((now - lastActiveMeasurementMs) >= (intervalS * 1000UL)) {
            ClimateSample sample = {};
            if (measureClimate(sample)) {
                publishAndRecord(sample, readBatteryVoltage(MONITOR_BATTERY_PIN), true);
            }
            lastActiveMeasurementMs = now;
        }

        delay(100);
        return;
    }

    delay(1000);
}
