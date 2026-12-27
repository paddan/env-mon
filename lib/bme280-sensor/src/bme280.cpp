#include "bme280.h"
#include "BoardConfig.h"
#include <Arduino.h>
#include <Wire.h>
#include <bme280_compensation.h>
#include <esp_log.h>
#include <math.h>

namespace {
constexpr char TAG[] = "bme280";
constexpr uint8_t BME280_ADDRESSES[] = {0x76, 0x77};
constexpr uint8_t BME280_CHIP_ID = 0x60;

constexpr uint8_t REG_CALIB_A = 0x88;
constexpr uint8_t REG_CHIP_ID = 0xD0;
constexpr uint8_t REG_CALIB_B = 0xE1;
constexpr uint8_t REG_CTRL_HUM = 0xF2;
constexpr uint8_t REG_STATUS = 0xF3;
constexpr uint8_t REG_CTRL_MEAS = 0xF4;
constexpr uint8_t REG_CONFIG = 0xF5;
constexpr uint8_t REG_DATA = 0xF7;

constexpr uint8_t STATUS_MEASURING = 0x08;
constexpr uint8_t STATUS_COPYING_CALIBRATION = 0x01;
constexpr uint8_t OVERSAMPLING_X1 = 1;
constexpr uint8_t MODE_FORCED = 1;
constexpr uint32_t STARTUP_TIME_MS = 3;
constexpr uint32_t CONVERSION_TIME_MS = 10; // datasheet maximum is 9.3 ms with x1 oversampling
constexpr int32_t SKIPPED_20BIT = 0x80000;
constexpr int32_t SKIPPED_16BIT = 0x8000;

RTC_DATA_ATTR uint8_t sensorAddress = 0; // 0 = not detected yet
RTC_DATA_ATTR Bme280Calibration calibration = {};

bool readRegisters(uint8_t address, uint8_t reg, uint8_t *data, uint8_t length) {
    Wire.beginTransmission(address);
    Wire.write(reg);
    if (Wire.endTransmission(false) != 0 || Wire.requestFrom(address, length) != length) {
        return false;
    }
    return Wire.readBytes(data, length) == length;
}

bool writeRegister(uint8_t address, uint8_t reg, uint8_t value) {
    Wire.beginTransmission(address);
    Wire.write(reg);
    Wire.write(value);
    return Wire.endTransmission() == 0;
}

bool waitForStatusClear(uint8_t mask) {
    for (int attempt = 0; attempt < 10; attempt++) {
        uint8_t status = 0;
        if (!readRegisters(sensorAddress, REG_STATUS, &status, 1)) {
            return false;
        }
        if ((status & mask) == 0) {
            return true;
        }
        delay(1);
    }
    return false;
}

void scanI2CBus() {
    for (uint8_t address = 0x03; address <= 0x77; ++address) {
        Wire.beginTransmission(address);
        if (Wire.endTransmission() == 0) {
            ESP_LOGI(TAG, "I2C device found at 0x%02X", address);
        }
    }
}

bool detectSensor() {
#if MONITOR_BME280_SCAN_AT_BOOT
    scanI2CBus();
#endif
    delay(STARTUP_TIME_MS);
    for (uint8_t address : BME280_ADDRESSES) {
        uint8_t chipId = 0;
        if (!readRegisters(address, REG_CHIP_ID, &chipId, 1) || chipId != BME280_CHIP_ID) {
            continue;
        }

        uint8_t calibA[BME280_CALIB_A_LENGTH];
        uint8_t calibB[BME280_CALIB_B_LENGTH];
        sensorAddress = address;
        if (waitForStatusClear(STATUS_COPYING_CALIBRATION) &&
            readRegisters(address, REG_CALIB_A, calibA, sizeof(calibA)) &&
            readRegisters(address, REG_CALIB_B, calibB, sizeof(calibB)) && writeRegister(address, REG_CONFIG, 0)) {
            calibration = bme280ParseCalibration(calibA, calibB);
            ESP_LOGI(TAG, "BME280 initialized at I2C address 0x%02X", address);
            return true;
        }
        sensorAddress = 0;
    }

    ESP_LOGE(TAG, "Could not find BME280 at 0x76 or 0x77 (SDA=%d, SCL=%d)", MONITOR_BME280_SDA_PIN,
             MONITOR_BME280_SCL_PIN);
    return false;
}

bool readRawSample(int32_t &adcT, int32_t &adcP, int32_t &adcH) {
    // CTRL_HUM only takes effect after the following CTRL_MEAS write, which also starts the conversion.
    if (!writeRegister(sensorAddress, REG_CTRL_HUM, OVERSAMPLING_X1) ||
        !writeRegister(sensorAddress, REG_CTRL_MEAS, (OVERSAMPLING_X1 << 5) | (OVERSAMPLING_X1 << 2) | MODE_FORCED)) {
        return false;
    }
    delay(CONVERSION_TIME_MS);

    uint8_t d[8];
    if (!waitForStatusClear(STATUS_MEASURING) || !readRegisters(sensorAddress, REG_DATA, d, sizeof(d))) {
        return false;
    }
    adcP = (d[0] << 12) | (d[1] << 4) | (d[2] >> 4);
    adcT = (d[3] << 12) | (d[4] << 4) | (d[5] >> 4);
    adcH = (d[6] << 8) | d[7];
    return adcT != SKIPPED_20BIT && adcP != SKIPPED_20BIT && adcH != SKIPPED_16BIT;
}
} // namespace

Bme280Sensor::Bme280Sensor() : temperature(NAN), humidity(NAN), pressure(NAN) {}

bool Bme280Sensor::measure() {
    temperature = NAN;
    humidity = NAN;
    pressure = NAN;

    static bool wireStarted = false;
    if (!wireStarted) {
        wireStarted = Wire.begin(MONITOR_BME280_SDA_PIN, MONITOR_BME280_SCL_PIN, 100000);
    }

    if (sensorAddress == 0 && !detectSensor()) {
        return false;
    }

    int32_t adcT = 0;
    int32_t adcP = 0;
    int32_t adcH = 0;
    if (!readRawSample(adcT, adcP, adcH)) {
        ESP_LOGE(TAG, "BME280 read failed; the sensor will be detected again on the next measurement");
        sensorAddress = 0;
        return false;
    }

    const int32_t tFine = bme280FineTemperature(calibration, adcT);
    temperature = bme280TemperatureC(tFine);
    pressure = bme280PressureHpa(calibration, adcP, tFine);
    humidity = bme280HumidityPct(calibration, adcH, tFine);
    return true;
}
