#include "BoardConfig.h"
#include "ThreadSleep.h"
#include <Arduino.h>
#include "Climate.h"
#include <Matter.h>
#include <MatterButton.h>
#include <Preferences.h>
#include <app/server/Server.h>
#include <battery.h>
#include <esp_openthread.h>
#include <bootloader_random.h>
#include <esp_random.h>
#include <functional>
#include <hal/usb_serial_jtag_ll.h>
#include <nvs_flash.h>
#include <openthread/thread.h>
#include <platform/ThreadStackManager.h>
#include <qrcode.h>
#include <reset_sequence.h>
#include <setup_payload/OnboardingCodesUtil.h>
#include <setup_payload/SetupPayload.h>
#include <thread_scan_retry.h>

#if !CONFIG_ENABLE_MATTER_OVER_THREAD || !CONFIG_ENABLE_CHIPOBLE
#error "EnvMon needs Matter over Thread with BLE commissioning"
#endif

namespace {
namespace Power = chip::app::Clusters::PowerSource;
constexpr char TAG[] = "envmon-thread";
static_assert(MONITOR_MEASURE_INTERVAL_S > 0 && MONITOR_USB_MEASURE_INTERVAL_S > 0);

MatterTemperatureSensor temperature;
MatterHumiditySensor humidity;
MatterPressureSensor pressure;
MatterButton button;
uint16_t batteryEndpoint;
uint32_t lastMeasurementMs;
uint32_t lastStatusMs;

ClimateSample lastSample;

char deviceSerial[13];

bool checkResetButton() {
    const auto cause = esp_reset_reason();
    if (cause == ESP_RST_DEEPSLEEP) {
        return false;
    }
    Preferences prefs;
    if (!prefs.begin("envmon", false)) {
        return false;
    }
    const bool powerOn = cause == ESP_RST_POWERON || cause == ESP_RST_EXT;
    return pairingResetRequested(prefs, powerOn, [](uint32_t ms) {
        // The count is committed. A reset is safe from this point onwards.
        pinMode(LED_BUILTIN, OUTPUT);
        digitalWrite(LED_BUILTIN, LOW);
        delay(80);
        digitalWrite(LED_BUILTIN, HIGH);
        delay(80);
        pinMode(LED_BUILTIN, INPUT);
        delay(ms - 160);
    });
}

// Keep the factory setup PIN outside the default NVS erased by Matter reset.
// Only create a PIN for a missing key. Never erase the partition on errors.
bool loadSetupPin(uint32_t &pin) {
    nvs_handle_t handle;
    if (nvs_flash_init_partition("label") != ESP_OK ||
        nvs_open_from_partition("label", "envmon", NVS_READWRITE, &handle) != ESP_OK) {
        return false;
    }
    esp_err_t result = nvs_get_u32(handle, deviceSerial, &pin);
    if (result == ESP_ERR_NVS_NOT_FOUND) {
        bootloader_random_enable();
        do {
            pin = esp_random() & 0x07FFFFFFU;
        } while (!chip::PayloadContents::IsValidSetupPIN(pin));
        bootloader_random_disable();
        result = nvs_set_u32(handle, deviceSerial, pin);
        if (result == ESP_OK) {
            result = nvs_commit(handle);
        }
    }
    nvs_close(handle);
    return result == ESP_OK && chip::PayloadContents::IsValidSetupPIN(pin);
}

bool configureIdentity() {
    const uint64_t mac = ESP.getEfuseMac();
    snprintf(deviceSerial, sizeof(deviceSerial), "%012llX", static_cast<unsigned long long>(mac));
    uint32_t pin = 0;
    return loadSetupPin(pin) && Matter.setVendorName("JPL Design") && Matter.setProductName("EnvMon") &&
           Matter.setDeviceName("EnvMon") && Matter.setSerialNumber(deviceSerial) &&
           Matter.setSetupDiscriminator((mac >> 32) & 0xFFF) &&
           Matter.setSetupPasscode(pin);
}

// Arduino has no battery wrapper. Add a standard Power Source endpoint to the same Matter node.
bool addBatteryEndpoint() {
    namespace Battery = esp_matter::cluster::power_source;
    esp_matter::endpoint::power_source::config_t config;
    config.power_source.status = static_cast<uint8_t>(Power::PowerSourceStatusEnum::kActive);
    config.power_source.feature_flags = Battery::feature::battery::get_id();
    strcpy(config.power_source.description, "Battery");
    auto *ep = esp_matter::endpoint::power_source::create(esp_matter::node::get(), &config, ENDPOINT_FLAG_NONE, nullptr);
    if (!ep) {
        return false;
    }
    batteryEndpoint = esp_matter::endpoint::get_id(ep);
    auto *cluster = esp_matter::cluster::get(ep, Power::Id);
    return cluster && Battery::attribute::create_bat_voltage(cluster, {}, 0, 65535) &&
           Battery::attribute::create_bat_percent_remaining(cluster, {}, 0, 200);
}

void updateBattery() {
    const float volts = readBatteryVoltage(MONITOR_BATTERY_PIN);
    nullable<uint32_t> millivolts;
    nullable<uint8_t> halfPercent;
    if (isfinite(volts) && volts > 0.0f) {
        millivolts = static_cast<uint32_t>(lroundf(volts * 1000));
        halfPercent = static_cast<uint8_t>(batteryPercentFromVoltage(volts) * 2);
    }
    auto voltage = esp_matter_nullable_uint32(millivolts);
    auto remaining = esp_matter_nullable_uint8(halfPercent);
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    const auto v = esp_matter::attribute::update(batteryEndpoint, Power::Id, Power::Attributes::BatVoltage::Id, &voltage);
    const auto p = esp_matter::attribute::update(batteryEndpoint, Power::Id, Power::Attributes::BatPercentRemaining::Id,
                                                 &remaining);
    if (v != ESP_OK || p != ESP_OK) {
        ESP_LOGE(TAG, "Power Source update failed (%d, %d)", v, p);
    }
}

bool startMatter(const ClimateSample &sample) {
    // Select before creating the first endpoint so the phone sees Thread on endpoint 0.
    if (!Matter.selectNetwork(MATTER_NETWORK_THREAD) || !configureIdentity() ||
        !temperature.begin(sample.temperatureC) || !humidity.begin(sample.humidityPct) ||
        !pressure.begin(round(sample.pressureHpa)) || !addBatteryEndpoint()) {
        return false;
    }
    Matter.begin();
    if (!Matter.isStackStarted()) {
        return false;
    }
    using namespace chip::DeviceLayer;
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    // esp-matter can return before launching the event loop. ScanNetworks
    // needs that loop even before the commissioner provides a Thread dataset.
    if (!xTaskGetHandle("ot_task")) {
        if (!esp_openthread_get_instance()) {
            ESP_LOGE(TAG, "OpenThread instance missing");
            return false;
        }
        if (ThreadStackMgr().StartThreadTask() != CHIP_NO_ERROR || !xTaskGetHandle("ot_task")) {
            ESP_LOGE(TAG, "Cannot start Thread event loop");
            return false;
        }
    }
    return true;
}

// Draw locally instead of sending the setup code to a QR rendering website.
// Each UTF-8 character covers two rows. Include the four-module quiet zone.
void printPairingQr(bool exportLabel = false) {
    char payload[64] = {};
    chip::MutableCharSpan qr(payload, sizeof(payload));
    {
        esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
        const chip::RendezvousInformationFlags ble(chip::RendezvousInformationFlag::kBLE);
        if (GetQRCode(qr, ble) != CHIP_NO_ERROR) {
            Serial.println("QR generation failed");
            return;
        }
    }
    if (exportLabel) {
        Serial.printf("ENVMON-LABEL %s %s %s\n", deviceSerial, payload, Matter.getManualPairingCode().c_str());
        return;
    }
    auto config = ESP_QRCODE_CONFIG_DEFAULT();
    config.max_qrcode_version = 3;
    config.display_func = [](esp_qrcode_handle_t code) {
        const int size = esp_qrcode_get_size(code);
        auto dark = [&](int x, int y) {
            return x >= 0 && y >= 0 && x < size && y < size && esp_qrcode_get_module(code, x, y);
        };
        for (int y = -4; y < size + 4; y += 2) {
            String row;
            row.reserve((size + 8) * 3);
            for (int x = -4; x < size + 4; ++x) {
                // Light foreground on a dark terminal.
                row += dark(x, y) ? (dark(x, y + 1) ? " " : "▄") : (dark(x, y + 1) ? "▀" : "█");
            }
            Serial.println(row);
        }
    };
    esp_qrcode_generate(&config, payload);
}

struct PairingState {
    bool paired;
    bool windowOpen;
    bool inProgress;
};

PairingState pairingState() {
    esp_matter::lock::ScopedChipStackLock lock(portMAX_DELAY);
    auto &server = chip::Server::GetInstance();
    return {Matter.isDeviceCommissioned(), server.GetCommissioningWindowManager().IsCommissioningWindowOpen(),
            !server.GetFailSafeContext().IsFailSafeFullyDisarmed()};
}

void updatePairingLed() {
    // Same pulse as the RESET acknowledgement, without blocking Matter or
    // button handling. Release the LED pin between flashes and before sleep.
    static uint32_t lastPulse;
    static uint8_t phase;
    const uint32_t elapsed = millis() - lastPulse;
    if (phase && elapsed >= 200) {
        pinMode(LED_BUILTIN, INPUT);
        phase = 0;
    } else if (phase == 1 && elapsed >= 100) {
        digitalWrite(LED_BUILTIN, HIGH);
        phase = 2;
    }
    if (elapsed >= 1000) {
        lastPulse = millis();
        const auto state = pairingState();
        if (state.windowOpen || state.inProgress) {
            pinMode(LED_BUILTIN, OUTPUT);
            digitalWrite(LED_BUILTIN, LOW);
            phase = 1;
        }
    }
}

void showStatus() {
    lastStatusMs = millis();
    if (!Serial) {
        return;
    }
    const auto [paired, windowOpen, inProgress] = pairingState();
    if (paired) {
        Serial.printf("EnvMon paired, Thread %s\n", Matter.isThreadConnected() ? "connected" : "disconnected");
    } else if (windowOpen) {
        printPairingQr();
        Serial.printf("EnvMon Matter over Thread - manual pairing code: %s\n", Matter.getManualPairingCode().c_str());
    } else {
        Serial.println("Restart EnvMon to open the Matter pairing window");
    }
}

void updateMeasurements() {
    ClimateSample sample;
    if (measureClimate(sample)) {
        const bool t = temperature.setTemperature(sample.temperatureC);
        const bool h = humidity.setHumidity(sample.humidityPct);
        const bool p = pressure.setPressure(round(sample.pressureHpa));
        if (!t || !h || !p) {
            ESP_LOGE(TAG, "Matter measurement update failed");
        } else {
            lastSample = sample;
        }
    }
    updateBattery();
    lastMeasurementMs = millis();
}
} // namespace

// Matter allocates zero bytes for an empty list of Thread networks. ESP-IDF
// returns null for that, so the phone gets a failure and ends the pairing.
extern "C" void *__real__ZN4chip8Platform11MemoryAllocEj(size_t size);
extern "C" void *__wrap__ZN4chip8Platform11MemoryAllocEj(size_t size) {
    return __real__ZN4chip8Platform11MemoryAllocEj(size ? size : 1);
}

// The SDK is built for both networks and starts Wi-Fi even when Thread is
// selected. It never connects, but costs power and shares the radio.
extern "C" CHIP_ERROR __wrap__ZN4chip11DeviceLayer23ConnectivityManagerImpl8InitWiFiEv(void *) {
    return CHIP_NO_ERROR;
}

extern "C" decltype(otThreadDiscover) __real_otThreadDiscover;
extern "C" otError __wrap_otThreadDiscover(otInstance *instance, uint32_t channels, uint16_t panId, bool joiner,
                                           bool eui64Filter, otHandleActiveScanResult report, void *context) {
    static struct {
        std::function<otError()> start;
        otHandleActiveScanResult report;
        void *context;
        ThreadScanRetry retry;
    } scan;
    // OpenThread allows a new scan from the callback that ends the previous one.
    const auto start = [=] {
        return __real_otThreadDiscover(instance, channels, panId, joiner, eui64Filter, [](otActiveScanResult *network, void *) {
            if (!scan.retry.repeat(network, [] { return scan.start() == OT_ERROR_NONE; })) {
                scan.report(network, scan.context);
            }
        }, nullptr);
    };
    // The caller holds the OpenThread lock, so no result can arrive before this is stored.
    const otError error = start();
    if (error == OT_ERROR_NONE) {
        scan = {start, report, context, {}};
    }
    return error;
}

void setup() {
    // A packet sent during reset can be pending when HWCDC clears its
    // interrupt flags. Drain that stale packet before enabling USB RX.
    uint8_t stale[64];
    usb_serial_jtag_ll_read_rxfifo(stale, sizeof(stale));
    Serial.begin(115200);
    Serial.setDebugOutput(true);
    const bool resetPairing = checkResetButton();

    if constexpr (MONITOR_THREAD_DEEP_SLEEP) {
        ThreadSleep::prepareButton();
    }
    // Never advertise fabricated readings while waiting for the first valid conversion.
    while (!measureClimate(lastSample)) {
        ESP_LOGE(TAG, "Waiting for BME280 before starting Matter");
        if constexpr (MONITOR_THREAD_DEEP_SLEEP) {
            ThreadSleep::retryLater();
        }
        delay(5000);
    }
    if constexpr (MONITOR_THREAD_DEEP_SLEEP) {
        ThreadSleep::beforeNetwork(lastSample);
    }
    button.setActiveLow(!MONITOR_RESET_ACTIVE_HIGH);
    button.setLongHoldMs(3000);
    if (!button.begin(MONITOR_RESET_PIN, MONITOR_RESET_ACTIVE_HIGH ? INPUT_PULLDOWN : INPUT_PULLUP) ||
        !startMatter(lastSample)) {
        ESP_LOGE(TAG, "Matter initialization failed");
        if constexpr (MONITOR_THREAD_DEEP_SLEEP) {
            ThreadSleep::retryLater();
        }
        delay(30000);
        ESP.restart();
        return;
    }
    // Removing the device in Home Assistant can leave the Thread credentials behind, so clear an unpaired board too.
    if (resetPairing) {
        Serial.println("RESET pressed three times. Forgetting Matter and Thread credentials");
        Matter.decommission();
        return;
    }
    if constexpr (MONITOR_THREAD_DEEP_SLEEP) {
        ThreadSleep::begin();
    }
    updateBattery();
    lastMeasurementMs = millis();
    showStatus();
}

void loop() {
    updatePairingLed();
    // Explicit local USB request for printing, including after commissioning.
    static constexpr char request[] = "ENVMON-LABEL\n";
    static size_t matched = 0;
    while (Serial.available()) {
        const int c = Serial.read();
        matched = c == request[matched] ? matched + 1 : 0;
        if (matched == sizeof(request) - 1) {
            matched = 0;
            printPairingQr(true);
        }
    }
    const auto event = button.poll();
    if (event == MATTER_BUTTON_LONG_HOLD) {
        Serial.println("Forgetting Matter and Thread credentials");
        Matter.decommission();
        return;
    }

    const uint32_t intervalS = HWCDC::isPlugged() ? MONITOR_USB_MEASURE_INTERVAL_S : MONITOR_MEASURE_INTERVAL_S;
    if (event == MATTER_BUTTON_CLICK || millis() - lastMeasurementMs >= intervalS * 1000UL) {
        updateMeasurements();
    }
    if (millis() - lastStatusMs >= 10000UL) {
        showStatus();
    }
    if constexpr (MONITOR_THREAD_DEEP_SLEEP) {
        ThreadSleep::poll(lastSample, button.isPressed());
    }
    delay(50);
}
