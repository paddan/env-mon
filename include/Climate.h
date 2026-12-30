#pragma once

#include <bme280.h>
#include <esp_log.h>
#include <measurement.h>

inline bool measureClimate(ClimateSample &sample) {
    constexpr char TAG[] = "envmon-climate";
    static Bme280Sensor climateSensor;
    if (!climateSensor.measure()) {
        return false;
    }
    sample = {climateSensor.temperature, climateSensor.humidity, climateSensor.pressure};
    ESP_LOGI(TAG, "Measurement: temp=%.2f C, humidity=%.2f %%, pressure=%.1f hPa", sample.temperatureC,
             sample.humidityPct, sample.pressureHpa);

    if (!isValidClimate(sample)) {
        ESP_LOGE(TAG, "BME280 reading out of physical range, discarding");
        return false;
    }
    return true;
}
