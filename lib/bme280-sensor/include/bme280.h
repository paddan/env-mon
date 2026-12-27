#pragma once

#include <stdint.h>

// Forced-mode BME280 driver. The sensor sleeps between calls, and its address and calibration are kept in RTC
// memory so that a wakeup costs a single conversion (about 10 ms) instead of a full sensor initialisation.
class Bme280Sensor {
  public:
    float temperature;
    float humidity;
    float pressure;

    Bme280Sensor();
    // Returns false and leaves NAN values when the sensor is missing or the reading is invalid.
    bool measure();
};
