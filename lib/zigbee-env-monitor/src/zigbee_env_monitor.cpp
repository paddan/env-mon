#include "zigbee_env_monitor.h"
#include "BoardConfig.h"
#include <Arduino.h>
#include <Zigbee.h>
#include <ep/ZigbeeAnalog.h>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <esp_ieee802154.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <esp_zigbee_attribute.h>
#include <esp_zigbee_cluster.h>
#include <esp_zigbee_core.h>
#include <freertos/FreeRTOS.h>
#include <math.h>
#include <new>
#include <zcl/esp_zigbee_zcl_common.h>
#include <zcl/esp_zigbee_zcl_diagnostics.h>

#ifndef ZIGBEE_MODE_ED
#error "Zigbee end device mode is required. Add -DZIGBEE_MODE_ED in build flags."
#endif

namespace {
constexpr char TAG[] = "zigbee-env";
constexpr float TEMPERATURE_MIN_C = -40.0f;
constexpr float TEMPERATURE_MAX_C = 85.0f;
constexpr float HUMIDITY_MIN_PCT = 0.0f;
constexpr float HUMIDITY_MAX_PCT = 100.0f;
constexpr float TEMPERATURE_TOLERANCE_C = 0.1f;
constexpr float HUMIDITY_TOLERANCE_PCT = 0.1f;
constexpr float HUMIDITY_INITIAL_PCT = 50.0f;
constexpr int16_t PRESSURE_MIN_HPA = 300;
constexpr int16_t PRESSURE_MAX_HPA = 1100;
constexpr int16_t PRESSURE_TOLERANCE_HPA = 1;
constexpr size_t ZCL_MAX_TEXT_LENGTH = 32;
constexpr float BATTERY_MIN_V = 3.0f;
constexpr float BATTERY_MAX_V = 4.2f;
constexpr uint16_t CUSTOM_TX_POWER_CLUSTER_ID = 0xFC00;
constexpr uint16_t CUSTOM_TX_POWER_ATTR_ID = 0x0000;
constexpr float RSSI_MIN_DBM = -127.0f;
constexpr float RSSI_MAX_DBM = 20.0f;
constexpr int8_t LQI_RSSI_FLOOR_DBM = -80;
constexpr int8_t LQI_RSSI_CEILING_DBM = -30;
constexpr float TX_POWER_MIN_DBM = -40.0f;
constexpr float TX_POWER_MAX_DBM = 40.0f;
constexpr int8_t ADAPTIVE_TX_POWER_MIN_DBM = MONITOR_ZIGBEE_TX_POWER_MIN_DBM;
constexpr int8_t ADAPTIVE_TX_POWER_MAX_DBM = MONITOR_ZIGBEE_TX_POWER_MAX_DBM;
constexpr int8_t ADAPTIVE_TX_POWER_STEP_DBM = MONITOR_ZIGBEE_TX_POWER_STEP_DBM;
constexpr uint8_t ADAPTIVE_TX_POWER_CONFIRMED_REPORT_COUNT = MONITOR_ZIGBEE_TX_POWER_CONFIRMED_REPORT_COUNT;
constexpr uint32_t LINK_METRICS_MAX_AGE_MS = MONITOR_ZIGBEE_LINK_METRICS_MAX_AGE_MS;
constexpr uint16_t IEEE802154_BROADCAST_SHORT_ADDR = 0xFFFF;
constexpr uint32_t REPORT_CONFIRM_TIMEOUT_MS = MONITOR_REPORT_CONFIRM_TIMEOUT_MS;
// Keep-alive polls during the short awake window would only compete with the reports.
constexpr uint32_t KEEP_ALIVE_MS = 10000UL;

constexpr uint8_t CONFIRM_TEMPERATURE = 1U << 0;
constexpr uint8_t CONFIRM_HUMIDITY = 1U << 1;
constexpr uint8_t CONFIRM_PRESSURE = 1U << 2;

#if MONITOR_ZIGBEE_TX_POWER_STEP_DBM < 1
#error "MONITOR_ZIGBEE_TX_POWER_STEP_DBM must be >= 1"
#endif

#if MONITOR_ZIGBEE_TX_POWER_MIN_DBM > MONITOR_ZIGBEE_TX_POWER_MAX_DBM
#error "MONITOR_ZIGBEE_TX_POWER_MIN_DBM must be <= MONITOR_ZIGBEE_TX_POWER_MAX_DBM"
#endif

#if MONITOR_ZIGBEE_TX_POWER_CONFIRMED_REPORT_COUNT < 1
#error "MONITOR_ZIGBEE_TX_POWER_CONFIRMED_REPORT_COUNT must be >= 1"
#endif

#if MONITOR_ZIGBEE_LINK_METRICS_MAX_AGE_MS < 1
#error "MONITOR_ZIGBEE_LINK_METRICS_MAX_AGE_MS must be >= 1"
#endif

#if MONITOR_ZIGBEE_REJOIN_TIMEOUT_MS < 1
#error "MONITOR_ZIGBEE_REJOIN_TIMEOUT_MS must be >= 1"
#endif

RTC_DATA_ATTR bool adaptiveTxPowerInitialized = false;
RTC_DATA_ATTR int8_t adaptivePreferredTxPowerDbm = ADAPTIVE_TX_POWER_MIN_DBM;
RTC_DATA_ATTR uint8_t adaptiveConfirmedReportCount = 0;

enum class MacAddressMode : uint8_t {
    None = 0,
    Reserved = 1,
    Short = 2,
    Extended = 3,
};

struct ParsedMacHeader {
    bool valid;
    MacAddressMode destMode;
    MacAddressMode srcMode;
    uint16_t destShort;
    uint16_t srcShort;
    uint8_t destExtended[8];
    uint8_t srcExtended[8];
};

struct LinkMetricsSample {
    bool valid;
    int8_t rssiDbm;
    uint8_t lqi;
    uint16_t peerShort;
    bool peerShortValid;
    uint64_t capturedAtUs;
    bool fromAck;
};

portMUX_TYPE linkMetricsMux = portMUX_INITIALIZER_UNLOCKED;
LinkMetricsSample latestLinkMetrics = {};

// Bits for the reports the coordinator has confirmed, set from the Zigbee task.
std::atomic<uint8_t> confirmedReports{0};

void onDefaultResponse(zb_cmd_type_t command, esp_zb_zcl_status_t status, uint8_t, uint16_t cluster) {
    if (command != ZB_CMD_REPORT_ATTRIBUTE || status != ESP_ZB_ZCL_STATUS_SUCCESS) {
        return;
    }
    if (cluster == ESP_ZB_ZCL_CLUSTER_ID_TEMP_MEASUREMENT) {
        confirmedReports |= CONFIRM_TEMPERATURE;
    } else if (cluster == ESP_ZB_ZCL_CLUSTER_ID_REL_HUMIDITY_MEASUREMENT) {
        confirmedReports |= CONFIRM_HUMIDITY;
    } else if (cluster == ESP_ZB_ZCL_CLUSTER_ID_PRESSURE_MEASUREMENT) {
        confirmedReports |= CONFIRM_PRESSURE;
    }
}

uint16_t readLe16(const uint8_t *data) {
    return static_cast<uint16_t>(data[0]) | (static_cast<uint16_t>(data[1]) << 8);
}

bool isUnicastShortAddress(uint16_t address) {
    return address != IEEE802154_BROADCAST_SHORT_ADDR;
}

bool parseMacHeader(const uint8_t *frame, ParsedMacHeader &header) {
    header = {};
    if (frame == nullptr) {
        return false;
    }

    const uint8_t psduLength = frame[0];
    if (psduLength < 5) {
        return false;
    }

    const uint8_t *cursor = frame + 1;
    const uint8_t *const frameEnd = frame + 1 + psduLength;
    if ((cursor + 2) > frameEnd) {
        return false;
    }

    const uint16_t frameControl = readLe16(cursor);
    cursor += 2;

    const bool seqSuppressed = (frameControl & (1U << 8)) != 0;
    if (!seqSuppressed) {
        if ((cursor + 1) > frameEnd) {
            return false;
        }
        cursor += 1;
    }

    header.destMode = static_cast<MacAddressMode>((frameControl >> 10) & 0x3U);
    header.srcMode = static_cast<MacAddressMode>((frameControl >> 14) & 0x3U);
    const bool panIdCompression = (frameControl & (1U << 6)) != 0;

    if (header.destMode != MacAddressMode::None) {
        if ((cursor + 2) > frameEnd) {
            return false;
        }
        cursor += 2;

        if (header.destMode == MacAddressMode::Short) {
            if ((cursor + 2) > frameEnd) {
                return false;
            }
            header.destShort = readLe16(cursor);
            cursor += 2;
        } else if (header.destMode == MacAddressMode::Extended) {
            if ((cursor + 8) > frameEnd) {
                return false;
            }
            memcpy(header.destExtended, cursor, sizeof(header.destExtended));
            cursor += sizeof(header.destExtended);
        } else {
            return false;
        }
    }

    if (header.srcMode != MacAddressMode::None) {
        if (!panIdCompression) {
            if ((cursor + 2) > frameEnd) {
                return false;
            }
            cursor += 2;
        }

        if (header.srcMode == MacAddressMode::Short) {
            if ((cursor + 2) > frameEnd) {
                return false;
            }
            header.srcShort = readLe16(cursor);
            cursor += 2;
        } else if (header.srcMode == MacAddressMode::Extended) {
            if ((cursor + 8) > frameEnd) {
                return false;
            }
            memcpy(header.srcExtended, cursor, sizeof(header.srcExtended));
            cursor += sizeof(header.srcExtended);
        } else {
            return false;
        }
    }

    header.valid = true;
    return true;
}

bool addressMatchesLocalDevice(const ParsedMacHeader &header) {
    if (!header.valid) {
        return false;
    }

    if (header.destMode == MacAddressMode::Short) {
        return header.destShort == esp_ieee802154_get_short_address();
    }

    if (header.destMode == MacAddressMode::Extended) {
        uint8_t localExtended[8] = {};
        if (esp_ieee802154_get_extended_address(localExtended) != ESP_OK) {
            return false;
        }
        return memcmp(header.destExtended, localExtended, sizeof(localExtended)) == 0;
    }

    return false;
}

void storeLinkMetricsSample(int8_t rssiDbm, uint8_t lqi, uint16_t peerShort, bool peerShortValid, bool fromAck) {
    LinkMetricsSample sample = {};
    sample.valid = true;
    sample.rssiDbm = rssiDbm;
    sample.lqi = lqi;
    sample.peerShort = peerShort;
    sample.peerShortValid = peerShortValid;
    sample.capturedAtUs = static_cast<uint64_t>(esp_timer_get_time());
    sample.fromAck = fromAck;

    portENTER_CRITICAL_ISR(&linkMetricsMux);
    latestLinkMetrics = sample;
    portEXIT_CRITICAL_ISR(&linkMetricsMux);
}

bool loadFreshLinkMetricsSample(LinkMetricsSample &sample) {
    portENTER_CRITICAL(&linkMetricsMux);
    sample = latestLinkMetrics;
    portEXIT_CRITICAL(&linkMetricsMux);

    if (!sample.valid) {
        return false;
    }

    const uint64_t nowUs = static_cast<uint64_t>(esp_timer_get_time());
    if (nowUs < sample.capturedAtUs) {
        return false;
    }

    const uint64_t ageMs = (nowUs - sample.capturedAtUs) / 1000ULL;
    return ageMs <= LINK_METRICS_MAX_AGE_MS;
}

uint8_t deriveLqiFromRssi(int8_t rssiDbm) {
    if (rssiDbm <= LQI_RSSI_FLOOR_DBM) {
        return 0;
    }
    if (rssiDbm >= LQI_RSSI_CEILING_DBM) {
        return 255;
    }

    const int rangeDb = LQI_RSSI_CEILING_DBM - LQI_RSSI_FLOOR_DBM;
    const int offsetDb = rssiDbm - LQI_RSSI_FLOOR_DBM;
    return static_cast<uint8_t>((offsetDb * 255) / rangeDb);
}

int8_t clampTxPower(int valueDbm) {
    if (valueDbm < ADAPTIVE_TX_POWER_MIN_DBM) {
        return ADAPTIVE_TX_POWER_MIN_DBM;
    }
    if (valueDbm > ADAPTIVE_TX_POWER_MAX_DBM) {
        return ADAPTIVE_TX_POWER_MAX_DBM;
    }
    return static_cast<int8_t>(valueDbm);
}

void initializeAdaptiveTxPowerState() {
    if (adaptiveTxPowerInitialized) {
        adaptivePreferredTxPowerDbm = clampTxPower(adaptivePreferredTxPowerDbm);
        return;
    }

    adaptivePreferredTxPowerDbm = ADAPTIVE_TX_POWER_MIN_DBM;
    adaptiveConfirmedReportCount = 0;
    adaptiveTxPowerInitialized = true;
}

uint8_t batteryPercentFromVoltage(float voltage) {
    if (!isfinite(voltage)) {
        return 0;
    }
    if (voltage <= BATTERY_MIN_V) {
        return 0;
    }
    if (voltage >= BATTERY_MAX_V) {
        return 100;
    }
    return static_cast<uint8_t>(lroundf(((voltage - BATTERY_MIN_V) * 100.0f) / (BATTERY_MAX_V - BATTERY_MIN_V)));
}

uint8_t batteryDeciVolts(float voltage) {
    const float deciVolts = lroundf(voltage * 10.0f);
    if (!isfinite(deciVolts) || deciVolts < 0.0f) {
        return 0;
    }
    if (deciVolts > 255.0f) {
        return 255;
    }
    return static_cast<uint8_t>(deciVolts);
}

void configureZigbeeIdentity(char *manufacturerOut, size_t manufacturerSize, char *modelOut, size_t modelSize,
                             const char *manufacturer, const char *model) {
    const char *manufacturerValue = manufacturer != nullptr ? manufacturer : "EnvMon";
    const char *modelValue = model != nullptr ? model : "C6-BME280";

    snprintf(manufacturerOut, manufacturerSize, "%.*s", static_cast<int>(ZCL_MAX_TEXT_LENGTH), manufacturerValue);

    // Keep a short stable identifier derived from eFuse MAC so identical firmware images are still distinguishable.
    const uint32_t shortChipId = static_cast<uint32_t>(ESP.getEfuseMac() & 0xFFFFFULL);
    const char *placeholder = strstr(modelValue, "XXXXX");
    if (placeholder != nullptr) {
        const size_t prefixLen = static_cast<size_t>(placeholder - modelValue);
        const char *suffix = placeholder + strlen("XXXXX");
        char expandedModel[64];
        snprintf(expandedModel, sizeof(expandedModel), "%.*s%05lX%s", static_cast<int>(prefixLen), modelValue,
                 static_cast<unsigned long>(shortChipId), suffix);
        snprintf(modelOut, modelSize, "%.*s", static_cast<int>(ZCL_MAX_TEXT_LENGTH), expandedModel);
        return;
    }

    constexpr size_t suffixLength = 1 + 5; // "-XXXXX"
    constexpr size_t maxBaseLength = ZCL_MAX_TEXT_LENGTH - suffixLength;
    snprintf(modelOut, modelSize, "%.*s-%05lX", static_cast<int>(maxBaseLength), modelValue,
             static_cast<unsigned long>(shortChipId));
}
} // namespace

extern "C" void __real_esp_ieee802154_receive_done(uint8_t *frame, esp_ieee802154_frame_info_t *frame_info);
extern "C" void __real_esp_ieee802154_transmit_done(const uint8_t *frame, const uint8_t *ack,
                                                    esp_ieee802154_frame_info_t *ack_frame_info);

extern "C" void __wrap_esp_ieee802154_receive_done(uint8_t *frame, esp_ieee802154_frame_info_t *frame_info) {
    if (frame != nullptr && frame_info != nullptr) {
        ParsedMacHeader header = {};
        if (parseMacHeader(frame, header) && addressMatchesLocalDevice(header)) {
            bool peerShortValid = false;
            uint16_t peerShort = 0;
            if (header.srcMode == MacAddressMode::Short && isUnicastShortAddress(header.srcShort)) {
                peerShortValid = true;
                peerShort = header.srcShort;
            }

            if (header.srcMode == MacAddressMode::Short || header.srcMode == MacAddressMode::Extended) {
                storeLinkMetricsSample(frame_info->rssi, frame_info->lqi, peerShort, peerShortValid, false);
            }
        }
    }

    __real_esp_ieee802154_receive_done(frame, frame_info);
}

extern "C" void __wrap_esp_ieee802154_transmit_done(const uint8_t *frame, const uint8_t *ack,
                                                    esp_ieee802154_frame_info_t *ack_frame_info) {
    if (frame != nullptr && ack != nullptr && ack_frame_info != nullptr) {
        ParsedMacHeader header = {};
        if (parseMacHeader(frame, header) && header.destMode == MacAddressMode::Short &&
            isUnicastShortAddress(header.destShort)) {
            storeLinkMetricsSample(ack_frame_info->rssi, ack_frame_info->lqi, header.destShort, true, true);
        }
    }

    __real_esp_ieee802154_transmit_done(frame, ack, ack_frame_info);
}

class ZigbeeTempSensorWithLinkMetrics : public ZigbeeTempSensor {
  public:
    explicit ZigbeeTempSensorWithLinkMetrics(uint8_t endpoint)
        : ZigbeeTempSensor(endpoint), lastLqi_(ESP_ZB_ZCL_DIAGNOSTICS_LAST_LQI_DEFAULT_VALUE),
          lastRssi_(ESP_ZB_ZCL_DIAGNOSTICS_LAST_RSSI_DEFAULT_VALUE), txPowerDbm_(0), metricsReady_(false) {}

    bool addLinkMetricClusters() {
        if (metricsReady_) {
            return true;
        }

        esp_zb_diagnostics_cluster_cfg_t diagnosticsCfg = {};
        esp_zb_attribute_list_t *diagnosticsCluster = esp_zb_diagnostics_cluster_create(&diagnosticsCfg);
        if (diagnosticsCluster == nullptr) {
            ESP_LOGE(TAG, "Failed to create diagnostics cluster");
            return false;
        }

        if (!addDiagAttr(diagnosticsCluster, ESP_ZB_ZCL_ATTR_DIAGNOSTICS_LAST_LQI_ID, &lastLqi_)) {
            return false;
        }
        if (!addDiagAttr(diagnosticsCluster, ESP_ZB_ZCL_ATTR_DIAGNOSTICS_LAST_RSSI_ID, &lastRssi_)) {
            return false;
        }

        esp_err_t ret = esp_zb_cluster_list_add_diagnostics_cluster(_cluster_list, diagnosticsCluster,
                                                                    ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to add diagnostics cluster: 0x%x", ret);
            return false;
        }

        esp_zb_attribute_list_t *txPowerCluster = esp_zb_zcl_attr_list_create(CUSTOM_TX_POWER_CLUSTER_ID);
        if (txPowerCluster == nullptr) {
            ESP_LOGE(TAG, "Failed to create custom tx-power cluster");
            return false;
        }

        ret = esp_zb_custom_cluster_add_custom_attr(txPowerCluster, CUSTOM_TX_POWER_ATTR_ID, ESP_ZB_ZCL_ATTR_TYPE_S8,
                                                    ESP_ZB_ZCL_ATTR_ACCESS_READ_ONLY | ESP_ZB_ZCL_ATTR_ACCESS_REPORTING,
                                                    &txPowerDbm_);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to add custom tx-power attribute: 0x%x", ret);
            return false;
        }

        ret = esp_zb_cluster_list_add_custom_cluster(_cluster_list, txPowerCluster, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE);
        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "Failed to add custom tx-power cluster: 0x%x", ret);
            return false;
        }

        metricsReady_ = true;
        return true;
    }

    bool setLastLqi(uint8_t lqi) {
        if (!metricsReady_) {
            return false;
        }
        lastLqi_ = lqi;
        return setAttr(ESP_ZB_ZCL_CLUSTER_ID_DIAGNOSTICS, ESP_ZB_ZCL_ATTR_DIAGNOSTICS_LAST_LQI_ID, &lastLqi_);
    }

    bool setLastRssi(int8_t rssiDbm) {
        if (!metricsReady_) {
            return false;
        }
        lastRssi_ = rssiDbm;
        return setAttr(ESP_ZB_ZCL_CLUSTER_ID_DIAGNOSTICS, ESP_ZB_ZCL_ATTR_DIAGNOSTICS_LAST_RSSI_ID, &lastRssi_);
    }

    bool setTxPowerDbm(int8_t txPowerDbm) {
        if (!metricsReady_) {
            return false;
        }
        txPowerDbm_ = txPowerDbm;
        return setAttr(CUSTOM_TX_POWER_CLUSTER_ID, CUSTOM_TX_POWER_ATTR_ID, &txPowerDbm_);
    }

  private:
    bool addDiagAttr(esp_zb_attribute_list_t *cluster, uint16_t attrId, void *value) {
        const esp_err_t ret = esp_zb_diagnostics_cluster_add_attr(cluster, attrId, value);
        if (ret == ESP_OK) {
            return true;
        }
        ESP_LOGE(TAG, "Failed adding diagnostics attribute 0x%04x: 0x%x", attrId, ret);
        return false;
    }

    bool setAttr(uint16_t clusterId, uint16_t attrId, void *value) {
        esp_zb_lock_acquire(portMAX_DELAY);
        const esp_zb_zcl_status_t status = esp_zb_zcl_set_attribute_val(
            getEndpoint(), clusterId, ESP_ZB_ZCL_CLUSTER_SERVER_ROLE, attrId, value, false);
        esp_zb_lock_release();
        if (status != ESP_ZB_ZCL_STATUS_SUCCESS) {
            ESP_LOGW(TAG, "Failed setting cluster=0x%04x attr=0x%04x status=0x%x", clusterId, attrId, status);
            return false;
        }
        return true;
    }

    uint8_t lastLqi_;
    int8_t lastRssi_;
    int8_t txPowerDbm_;
    bool metricsReady_;
};

class ZigbeeRuntime {
  public:
    ZigbeeRuntime(uint8_t sensorEndpoint, uint8_t pressureEndpoint, uint8_t rssiEndpoint, uint8_t txPowerEndpoint)
        : tempSensor(sensorEndpoint), pressureSensor(pressureEndpoint), rssiSensor(rssiEndpoint),
          txPowerSensor(txPowerEndpoint) {}

    ZigbeeTempSensorWithLinkMetrics tempSensor;
    ZigbeePressureSensor pressureSensor;
    ZigbeeAnalog rssiSensor;
    ZigbeeAnalog txPowerSensor;
    char manufacturerIdentity[ZCL_MAX_TEXT_LENGTH + 1];
    char modelIdentity[ZCL_MAX_TEXT_LENGTH + 1];
};

alignas(ZigbeeRuntime) static uint8_t runtimeStorage[sizeof(ZigbeeRuntime)];
static bool runtimeInitialized = false;

ZigbeeEnvMonitor::ZigbeeEnvMonitor(const ZigbeeReportingConfig &reportingConfig, const ZigbeeJoinConfig &joinConfig)
    : reportingConfig_(reportingConfig), joinConfig_(joinConfig), lastJoinStatusLogMs_(0),
      pairing_(false), zigbeeStarted_(false) {}

static ZigbeeRuntime &getRuntime(const ZigbeeReportingConfig &reportingConfig) {
    if (!runtimeInitialized) {
        // Placement-new into static storage: avoids heap fragmentation while preserving C++ object
        // construction/destruction semantics for objects that must live for the full boot lifetime.
        new (runtimeStorage) ZigbeeRuntime(reportingConfig.sensorEndpoint, reportingConfig.pressureEndpoint,
                                           reportingConfig.rssiEndpoint, reportingConfig.txPowerEndpoint);
        runtimeInitialized = true;
    }
    return *reinterpret_cast<ZigbeeRuntime *>(runtimeStorage);
}

void ZigbeeEnvMonitor::addAndConfigureEndpoints() {
    ZigbeeRuntime &r = getRuntime(reportingConfig_);
    configureZigbeeIdentity(r.manufacturerIdentity, sizeof(r.manufacturerIdentity), r.modelIdentity,
                            sizeof(r.modelIdentity), reportingConfig_.manufacturer, reportingConfig_.model);
    ESP_LOGI(TAG, "Zigbee identity: manufacturer='%s', model='%s'", r.manufacturerIdentity, r.modelIdentity);

    r.tempSensor.setManufacturerAndModel(r.manufacturerIdentity, r.modelIdentity);
    r.tempSensor.setPowerSource(ZB_POWER_SOURCE_BATTERY, 100, 42);
    r.tempSensor.setMinMaxValue(TEMPERATURE_MIN_C, TEMPERATURE_MAX_C);
    r.tempSensor.setTolerance(TEMPERATURE_TOLERANCE_C);
    r.tempSensor.addHumiditySensor(HUMIDITY_MIN_PCT, HUMIDITY_MAX_PCT, HUMIDITY_TOLERANCE_PCT, HUMIDITY_INITIAL_PCT);
    if (!r.tempSensor.addLinkMetricClusters()) {
        ESP_LOGW(TAG,
                 "Link metric clusters could not be configured; RSSI/LQI/TX-power Zigbee reporting will be disabled");
    }

    r.pressureSensor.setManufacturerAndModel(r.manufacturerIdentity, r.modelIdentity);
    r.pressureSensor.setMinMaxValue(PRESSURE_MIN_HPA, PRESSURE_MAX_HPA);
    r.pressureSensor.setTolerance(PRESSURE_TOLERANCE_HPA);

    r.rssiSensor.setManufacturerAndModel(r.manufacturerIdentity, r.modelIdentity);
    r.rssiSensor.addAnalogInput();
    r.rssiSensor.setAnalogInputApplication(ESP_ZB_ZCL_AI_SET_APP_TYPE_WITH_ID(ESP_ZB_ZCL_AI_APP_TYPE_OTHER, 0x1001));
    r.rssiSensor.setAnalogInputDescription("RSSI (dBm)");
    r.rssiSensor.setAnalogInputResolution(1.0f);
    r.rssiSensor.setAnalogInputMinMax(RSSI_MIN_DBM, RSSI_MAX_DBM);

    r.txPowerSensor.setManufacturerAndModel(r.manufacturerIdentity, r.modelIdentity);
    r.txPowerSensor.addAnalogInput();
    r.txPowerSensor.setAnalogInputApplication(ESP_ZB_ZCL_AI_SET_APP_TYPE_WITH_ID(ESP_ZB_ZCL_AI_APP_TYPE_OTHER, 0x1002));
    r.txPowerSensor.setAnalogInputDescription("TX Power (dBm)");
    r.txPowerSensor.setAnalogInputResolution(1.0f);
    r.txPowerSensor.setAnalogInputMinMax(TX_POWER_MIN_DBM, TX_POWER_MAX_DBM);

    ESP_LOGI(TAG, "Adding Zigbee temperature/humidity, pressure, RSSI and TX power endpoints");
    Zigbee.addEndpoint(&r.tempSensor);
    Zigbee.addEndpoint(&r.pressureSensor);
    Zigbee.addEndpoint(&r.rssiSensor);
    Zigbee.addEndpoint(&r.txPowerSensor);
}

bool ZigbeeEnvMonitor::beginEndDevice(bool eraseNetwork) {
    esp_zb_cfg_t config = ZIGBEE_DEFAULT_ED_CONFIG();
    config.nwk_cfg.zed_cfg.ed_timeout = ESP_ZB_ED_AGING_TIMEOUT_256MIN;
    config.nwk_cfg.zed_cfg.keep_alive = KEEP_ALIVE_MS;

    Zigbee.onGlobalDefaultResponse(onDefaultResponse);
    // begin() blocks until a paired device has rejoined, so this is the effective rejoin timeout. When pairing it
    // returns as soon as the stack is up and waitForNetworkJoin() applies the longer pairing timeout.
    Zigbee.setTimeout(joinConfig_.rejoinTimeoutMs);
    if (!Zigbee.begin(&config, eraseNetwork)) {
        zigbeeStarted_ = false;
        return false;
    }

    zigbeeStarted_ = true;
    pairing_ = eraseNetwork || esp_zb_bdb_is_factory_new();
    applyStartupTxPower();
    if (pairing_) {
        // Stored by the stack, so writing it again on every wakeup would only cost time and flash wear.
        configureReporting();
    }
    return true;
}

bool ZigbeeEnvMonitor::isPairing() const {
    return pairing_;
}

void ZigbeeEnvMonitor::configureReporting() {
    ZigbeeRuntime &r = getRuntime(reportingConfig_);
    r.tempSensor.setReporting(reportingConfig_.reportMinIntervalS, reportingConfig_.reportMaxIntervalS,
                              reportingConfig_.reportTempDeltaC);
    r.tempSensor.setHumidityReporting(reportingConfig_.reportMinIntervalS, reportingConfig_.reportMaxIntervalS,
                                      reportingConfig_.reportHumidityDeltaPct);
    r.pressureSensor.setReporting(reportingConfig_.reportMinIntervalS, reportingConfig_.reportMaxIntervalS,
                                  reportingConfig_.reportPressureDeltaHpa);
    r.rssiSensor.setAnalogInputReporting(reportingConfig_.reportMinIntervalS, reportingConfig_.reportMaxIntervalS,
                                         reportingConfig_.reportRssiDeltaDbm);
    r.txPowerSensor.setAnalogInputReporting(reportingConfig_.reportMinIntervalS, reportingConfig_.reportMaxIntervalS,
                                            reportingConfig_.reportTxPowerDeltaDbm);
}

bool ZigbeeEnvMonitor::waitForNetworkJoin(FactoryResetCheckFn factoryResetCheck) {
    if (!zigbeeStarted_) {
        ESP_LOGW(TAG, "Zigbee stack not started; skipping network join wait");
        return false;
    }

    const uint32_t effectiveJoinTimeoutMs = pairing_ ? joinConfig_.zigbeeStartTimeoutMs : joinConfig_.rejoinTimeoutMs;
    ESP_LOGI(TAG, "Waiting for Zigbee network join (pairing=%d, timeout=%lu ms)", pairing_,
             static_cast<unsigned long>(effectiveJoinTimeoutMs));
    const uint32_t joinStartMs = millis();
    lastJoinStatusLogMs_ = joinStartMs;

    while (!Zigbee.connected()) {
        if (factoryResetCheck != nullptr && factoryResetCheck()) {
            ESP_LOGW(TAG, "Factory reset requested before join");
            Zigbee.factoryReset();
        }

        const uint32_t now = millis();
        if ((now - lastJoinStatusLogMs_) >= joinConfig_.joinStatusLogIntervalMs) {
            ESP_LOGI(TAG, "Still waiting for Zigbee network join");
            lastJoinStatusLogMs_ = now;
        }
        if ((now - joinStartMs) >= effectiveJoinTimeoutMs) {
            ESP_LOGW(TAG, "Zigbee join timed out after %lu ms",
                     static_cast<unsigned long>(effectiveJoinTimeoutMs));
            return false;
        }
        delay(250);
    }

    ESP_LOGI(TAG, "Zigbee connected");
    if (pairing_) {
        // Keep maximum power for the interview, but start from the floor on the next wakeup.
        adaptiveConfirmedReportCount = 0;
        adaptivePreferredTxPowerDbm = ADAPTIVE_TX_POWER_MIN_DBM;
    }
    return true;
}

bool ZigbeeEnvMonitor::publishMeasurement(const ClimateSample &sample, float batteryVoltage, bool includeDiagnostics) {
    if (!Zigbee.connected()) {
        ESP_LOGW(TAG, "Zigbee is not connected; measurement not sent");
        return false;
    }

    ZigbeeRuntime &r = getRuntime(reportingConfig_);
    LinkMetricsSample linkMetrics = {};
    const bool linkMetricsFresh = loadFreshLinkMetricsSample(linkMetrics);
    int8_t txPowerDbm = 0;
    esp_zb_get_tx_power(&txPowerDbm);

    r.tempSensor.setTemperature(sample.temperatureC);
    r.tempSensor.setHumidity(sample.humidityPct);
    r.pressureSensor.setPressure(static_cast<int16_t>(lroundf(sample.pressureHpa)));

    // Always updated, because the stack may report these on its own and would otherwise send the boot defaults.
    const bool batteryValid = isfinite(batteryVoltage) && batteryVoltage > 0.0f;
    if (batteryValid) {
        r.tempSensor.setBatteryPercentage(batteryPercentFromVoltage(batteryVoltage));
        r.tempSensor.setBatteryVoltage(batteryDeciVolts(batteryVoltage));
    }
    if (linkMetricsFresh) {
        r.tempSensor.setLastRssi(linkMetrics.rssiDbm);
        r.tempSensor.setLastLqi(deriveLqiFromRssi(linkMetrics.rssiDbm));
        r.rssiSensor.setAnalogInput(static_cast<float>(linkMetrics.rssiDbm));
    }
    r.tempSensor.setTxPowerDbm(txPowerDbm);
    r.txPowerSensor.setAnalogInput(static_cast<float>(txPowerDbm));

    // Sent first, so that the confirmed climate reports below also indicate that these have left the queue.
    if (includeDiagnostics) {
        if (batteryValid) {
            r.tempSensor.reportBatteryPercentage();
        }
        if (linkMetricsFresh) {
            r.rssiSensor.reportAnalogInput();
        }
        r.txPowerSensor.reportAnalogInput();
    }

    confirmedReports = 0;
    uint8_t expectedReports = 0;
    if (r.tempSensor.reportTemperature()) {
        expectedReports |= CONFIRM_TEMPERATURE;
    }
    if (r.tempSensor.reportHumidity()) {
        expectedReports |= CONFIRM_HUMIDITY;
    }
    if (r.pressureSensor.report()) {
        expectedReports |= CONFIRM_PRESSURE;
    }

    const uint32_t startMs = millis();
    while ((confirmedReports & expectedReports) != expectedReports && (millis() - startMs) < REPORT_CONFIRM_TIMEOUT_MS) {
        delay(5);
    }

    // One confirmation is enough to know that the link works; a cluster without a binding never confirms.
    const bool confirmed = confirmedReports != 0;
    ESP_LOGI(TAG, "Report confirmed=0x%x/0x%x after %lu ms, rssi=%d dBm (%s), txPower=%d dBm, diagnostics=%d",
             confirmedReports.load(), expectedReports, static_cast<unsigned long>(millis() - startMs),
             linkMetrics.rssiDbm, linkMetricsFresh ? "fresh" : "n/a", txPowerDbm, includeDiagnostics);
    adaptTxPower(confirmed);
    return confirmed;
}

void ZigbeeEnvMonitor::factoryResetNetwork() {
    if (!isStarted()) {
        ESP_LOGW(TAG, "Zigbee stack not started; skipping network factory reset");
        return;
    }

    initializeAdaptiveTxPowerState();
    adaptivePreferredTxPowerDbm = ADAPTIVE_TX_POWER_MIN_DBM;
    adaptiveConfirmedReportCount = 0;
    ESP_LOGW(TAG, "Resetting Zigbee network state and restarting join");
    Zigbee.factoryReset();
}

bool ZigbeeEnvMonitor::isStarted() const {
    // The stack keeps trying in the background after begin() has timed out.
    return zigbeeStarted_ || Zigbee.connected();
}

void ZigbeeEnvMonitor::resetAdaptiveTxPowerRtcState() {
    adaptiveTxPowerInitialized = false;
    adaptivePreferredTxPowerDbm = ADAPTIVE_TX_POWER_MIN_DBM;
    adaptiveConfirmedReportCount = 0;
}

void ZigbeeEnvMonitor::applyStartupTxPower() {
    initializeAdaptiveTxPowerState();

    if (!pairing_) {
        setTxPowerDbm(adaptivePreferredTxPowerDbm, "Using adaptive Zigbee TX power for joined network");
        return;
    }

    setTxPowerDbm(ADAPTIVE_TX_POWER_MAX_DBM, "Using maximum Zigbee TX power for pairing");
}

void ZigbeeEnvMonitor::adaptTxPower(bool reportConfirmed) {
    if (pairing_) {
        return;
    }
    if (!reportConfirmed) {
        adaptiveConfirmedReportCount = 0;
        adaptivePreferredTxPowerDbm = clampTxPower(adaptivePreferredTxPowerDbm + ADAPTIVE_TX_POWER_STEP_DBM);
        setTxPowerDbm(adaptivePreferredTxPowerDbm, "Report not confirmed; increasing Zigbee TX power");
        return;
    }
    if (adaptivePreferredTxPowerDbm > ADAPTIVE_TX_POWER_MIN_DBM &&
        ++adaptiveConfirmedReportCount >= ADAPTIVE_TX_POWER_CONFIRMED_REPORT_COUNT) {
        adaptiveConfirmedReportCount = 0;
        adaptivePreferredTxPowerDbm = clampTxPower(adaptivePreferredTxPowerDbm - ADAPTIVE_TX_POWER_STEP_DBM);
    }
}

bool ZigbeeEnvMonitor::setTxPowerDbm(int8_t txPowerDbm, const char *reason) {
    const int8_t requestedTxPowerDbm = clampTxPower(txPowerDbm);
    int8_t currentTxPowerDbm = ADAPTIVE_TX_POWER_MIN_DBM;
    esp_zb_get_tx_power(&currentTxPowerDbm);
    if (currentTxPowerDbm == requestedTxPowerDbm) {
        return true;
    }

    esp_zb_set_tx_power(requestedTxPowerDbm);
    int8_t appliedTxPowerDbm = requestedTxPowerDbm;
    esp_zb_get_tx_power(&appliedTxPowerDbm);
    adaptivePreferredTxPowerDbm = clampTxPower(appliedTxPowerDbm);
    ESP_LOGI(TAG, "%s: %d dBm", reason, appliedTxPowerDbm);
    return appliedTxPowerDbm == requestedTxPowerDbm;
}
