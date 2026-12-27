#pragma once

#include <stdint.h>

// Integer compensation formulas from the Bosch BME280 datasheet (section 4.2.3).

struct Bme280Calibration {
    uint16_t t1;
    int16_t t2, t3;
    uint16_t p1;
    int16_t p2, p3, p4, p5, p6, p7, p8, p9;
    uint8_t h1;
    int16_t h2;
    uint8_t h3;
    int16_t h4, h5;
    int8_t h6;
};

constexpr uint8_t BME280_CALIB_A_LENGTH = 26; // registers 0x88..0xA1
constexpr uint8_t BME280_CALIB_B_LENGTH = 7;  // registers 0xE1..0xE7

inline Bme280Calibration bme280ParseCalibration(const uint8_t *a, const uint8_t *b) {
    const auto u16 = [](const uint8_t *p) { return static_cast<uint16_t>(p[0] | (p[1] << 8)); };
    const auto s16 = [&u16](const uint8_t *p) { return static_cast<int16_t>(u16(p)); };
    Bme280Calibration c = {};
    c.t1 = u16(a);
    c.t2 = s16(a + 2);
    c.t3 = s16(a + 4);
    c.p1 = u16(a + 6);
    c.p2 = s16(a + 8);
    c.p3 = s16(a + 10);
    c.p4 = s16(a + 12);
    c.p5 = s16(a + 14);
    c.p6 = s16(a + 16);
    c.p7 = s16(a + 18);
    c.p8 = s16(a + 20);
    c.p9 = s16(a + 22);
    c.h1 = a[25]; // a[24] (0xA0) is unused
    c.h2 = s16(b);
    c.h3 = b[2];
    c.h4 = static_cast<int16_t>((static_cast<int8_t>(b[3]) * 16) | (b[4] & 0x0F));
    c.h5 = static_cast<int16_t>((static_cast<int8_t>(b[5]) * 16) | (b[4] >> 4));
    c.h6 = static_cast<int8_t>(b[6]);
    return c;
}

inline int32_t bme280FineTemperature(const Bme280Calibration &c, int32_t adcT) {
    const int32_t var1 = (((adcT >> 3) - (static_cast<int32_t>(c.t1) * 2)) * c.t2) >> 11;
    const int32_t delta = (adcT >> 4) - static_cast<int32_t>(c.t1);
    const int32_t var2 = (((delta * delta) >> 12) * c.t3) >> 14;
    return var1 + var2;
}

inline float bme280TemperatureC(int32_t tFine) {
    return static_cast<float>((tFine * 5 + 128) >> 8) / 100.0f;
}

inline float bme280PressureHpa(const Bme280Calibration &c, int32_t adcP, int32_t tFine) {
    int64_t var1 = static_cast<int64_t>(tFine) - 128000;
    int64_t var2 = var1 * var1 * c.p6;
    var2 += var1 * c.p5 * 131072;
    var2 += static_cast<int64_t>(c.p4) * 34359738368LL;
    var1 = ((var1 * var1 * c.p3) >> 8) + (var1 * c.p2 * 4096);
    var1 = ((140737488355328LL + var1) * c.p1) >> 33;
    if (var1 == 0) {
        return 0.0f;
    }
    int64_t p = 1048576 - adcP;
    p = ((p * 2147483648LL - var2) * 3125) / var1;
    var1 = (static_cast<int64_t>(c.p9) * (p >> 13) * (p >> 13)) >> 25;
    var2 = (static_cast<int64_t>(c.p8) * p) >> 19;
    p = ((p + var1 + var2) >> 8) + static_cast<int64_t>(c.p7) * 16;
    return static_cast<float>(p) / 25600.0f;
}

inline float bme280HumidityPct(const Bme280Calibration &c, int32_t adcH, int32_t tFine) {
    int32_t v = tFine - 76800;
    v = ((((adcH * 16384) - (static_cast<int32_t>(c.h4) * 1048576) - (static_cast<int32_t>(c.h5) * v)) + 16384) >> 15) *
        (((((((v * c.h6) >> 10) * (((v * static_cast<int32_t>(c.h3)) >> 11) + 32768)) >> 10) + 2097152) * c.h2 + 8192) >>
         14);
    v -= (((((v >> 15) * (v >> 15)) >> 7) * static_cast<int32_t>(c.h1)) >> 4);
    v = v < 0 ? 0 : v;
    v = v > 419430400 ? 419430400 : v;
    return static_cast<float>(v >> 12) / 1024.0f;
}
