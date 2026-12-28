#pragma once

#include <driver/gpio.h>

// Allow overriding through build flags while keeping workable defaults for ESP32-C6 DevKitM-1.
#ifndef MONITOR_RESET_PIN
#define MONITOR_RESET_PIN GPIO_NUM_2
#endif

// Reset input polarity: 1 = active-high (pressed when pin is HIGH), 0 = active-low.
#ifndef MONITOR_RESET_ACTIVE_HIGH
#define MONITOR_RESET_ACTIVE_HIGH 0
#endif

#ifndef MONITOR_BATTERY_PIN
#ifdef ARDUINO_XIAO_ESP32C6
#define MONITOR_BATTERY_PIN GPIO_NUM_0
#else
#define MONITOR_BATTERY_PIN GPIO_NUM_4
#endif
#endif

#ifndef MONITOR_BATTERY_ATTENUATION
#define MONITOR_BATTERY_ATTENUATION ADC_11db
#endif

#ifndef MONITOR_BATTERY_ADC_SAMPLES
#define MONITOR_BATTERY_ADC_SAMPLES 16
#endif

#ifndef MONITOR_BATTERY_ADC_SAMPLE_DELAY_MS
#define MONITOR_BATTERY_ADC_SAMPLE_DELAY_MS 0
#endif

#ifndef MONITOR_BATTERY_DIVIDER_RATIO
#define MONITOR_BATTERY_DIVIDER_RATIO 2.0f
#endif

#ifndef MONITOR_BME280_SDA_PIN
#error "MONITOR_BME280_SDA_PIN must be provided via platformio.ini build_flags"
#endif

#ifndef MONITOR_BME280_SCL_PIN
#error "MONITOR_BME280_SCL_PIN must be provided via platformio.ini build_flags"
#endif

// How often the sensor is read. The radio stays off unless a report is due.
#ifndef MONITOR_MEASURE_INTERVAL_S
#define MONITOR_MEASURE_INTERVAL_S 300
#endif

// How often the sensor is read and reported while a USB host is connected and the device stays awake.
#ifndef MONITOR_USB_MEASURE_INTERVAL_S
#define MONITOR_USB_MEASURE_INTERVAL_S 10
#endif

// Shortest time between two change-triggered reports. This bounds the worst-case battery drain.
#ifndef MONITOR_REPORT_MIN_INTERVAL_S
#define MONITOR_REPORT_MIN_INTERVAL_S 600
#endif

// A report is sent at least this often even if nothing changes. Keep below ZHA's 6 h battery device timeout.
#ifndef MONITOR_REPORT_HEARTBEAT_S
#define MONITOR_REPORT_HEARTBEAT_S 3600
#endif

// Battery, RSSI and TX power are sent this often, together with a regular report.
#ifndef MONITOR_DIAGNOSTICS_INTERVAL_S
#define MONITOR_DIAGNOSTICS_INTERVAL_S 21600
#endif

#ifndef MONITOR_REPORT_TEMP_DELTA_C
#define MONITOR_REPORT_TEMP_DELTA_C 0.3f
#endif

#ifndef MONITOR_REPORT_HUMIDITY_DELTA_PCT
#define MONITOR_REPORT_HUMIDITY_DELTA_PCT 2.0f
#endif

#ifndef MONITOR_REPORT_PRESSURE_DELTA_HPA
#define MONITOR_REPORT_PRESSURE_DELTA_HPA 1.0f
#endif

// Upper limit for the doubling retry interval while the network is unreachable.
#ifndef MONITOR_RETRY_MAX_INTERVAL_S
#define MONITOR_RETRY_MAX_INTERVAL_S 3600
#endif

// Sleep time after a failed first pairing. A button press or reset starts a new attempt immediately.
#ifndef MONITOR_UNPAIRED_SLEEP_S
#define MONITOR_UNPAIRED_SLEEP_S 86400
#endif

// How long to wait for the coordinator to confirm a report before going back to sleep.
#ifndef MONITOR_REPORT_CONFIRM_TIMEOUT_MS
#define MONITOR_REPORT_CONFIRM_TIMEOUT_MS 1500UL
#endif

// Wake from deep sleep on the reset button. The pin must be an LP GPIO (GPIO0-GPIO7 on ESP32-C6).
#ifndef MONITOR_BUTTON_WAKEUP
#define MONITOR_BUTTON_WAKEUP 1
#endif

#ifndef MONITOR_BME280_SCAN_AT_BOOT
#define MONITOR_BME280_SCAN_AT_BOOT 0
#endif

#ifndef MONITOR_FIRST_JOIN_AWAKE_S
#define MONITOR_FIRST_JOIN_AWAKE_S 180
#endif

#ifndef MONITOR_DISABLE_DEEP_SLEEP
#define MONITOR_DISABLE_DEEP_SLEEP 0
#endif

// Transmitting takes a few milliseconds per report while a lost frame costs a second of reception at 74 mA,
// so a lower floor than this saves nothing in practice.
#ifndef MONITOR_ZIGBEE_TX_POWER_MIN_DBM
#define MONITOR_ZIGBEE_TX_POWER_MIN_DBM 8
#endif

#ifndef MONITOR_ZIGBEE_TX_POWER_MAX_DBM
#define MONITOR_ZIGBEE_TX_POWER_MAX_DBM 20
#endif

#ifndef MONITOR_ZIGBEE_TX_POWER_STEP_DBM
#define MONITOR_ZIGBEE_TX_POWER_STEP_DBM 4
#endif

#ifndef MONITOR_ZIGBEE_TX_POWER_CONFIRMED_REPORT_COUNT
#define MONITOR_ZIGBEE_TX_POWER_CONFIRMED_REPORT_COUNT 10
#endif

#ifndef MONITOR_ZIGBEE_LINK_METRICS_MAX_AGE_MS
#define MONITOR_ZIGBEE_LINK_METRICS_MAX_AGE_MS 120000UL
#endif

#ifndef MONITOR_ZIGBEE_REJOIN_TIMEOUT_MS
#define MONITOR_ZIGBEE_REJOIN_TIMEOUT_MS 8000UL
#endif

// Increment this value whenever RTC-persisted state (TX power learning, last reported values) should be
// invalidated after a firmware update. RTC RAM survives deep sleep but is not cleared on OTA flash.
#ifndef MONITOR_FIRMWARE_VERSION
#define MONITOR_FIRMWARE_VERSION 2UL
#endif
