#pragma once

#include <math.h>
#include <stdint.h>

struct ClimateSample {
    float temperatureC;
    float humidityPct;
    float pressureHpa;
};

inline bool isValidClimate(const ClimateSample &sample) {
    return sample.temperatureC >= -40.0f && sample.temperatureC <= 85.0f &&
           sample.humidityPct >= 0.0f && sample.humidityPct <= 100.0f &&
           sample.pressureHpa >= 300.0f && sample.pressureHpa <= 1100.0f;
}

// Linear estimate for the original single-cell LiPo, shared by both protocols.
inline uint8_t batteryPercentFromVoltage(float voltage) {
    constexpr float BATTERY_MIN_V = 3.0f;
    constexpr float BATTERY_MAX_V = 4.2f;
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
