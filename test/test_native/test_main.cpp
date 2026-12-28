#include <bme280_compensation.h>
#include <report_policy.h>
#include <tx_power_policy.h>
#include <unity.h>

namespace {
constexpr ReportPolicyConfig CONFIG = {
    .measureIntervalS = 300,
    .minReportIntervalS = 600,
    .heartbeatIntervalS = 3600,
    .diagnosticsIntervalS = 21600,
    .maxRetryIntervalS = 3600,
    .temperatureDeltaC = 0.3f,
    .humidityDeltaPct = 2.0f,
    .pressureDeltaHpa = 1.0f,
};
constexpr TxPowerConfig TX_CONFIG = {
    .minDbm = 8,
    .maxDbm = 20,
    .stepDbm = 4,
    .confirmedReportCount = 10,
    .weakRssiDbm = -75,
};
constexpr int8_t STRONG_RSSI_DBM = -60;
constexpr int8_t WEAK_RSSI_DBM = -93;
constexpr ClimateSample BASE = {21.0f, 40.0f, 1010.0f};

ReportState reported(uint32_t ageS) {
    ReportState state = {};
    recordReportSuccess(state, BASE, true);
    addElapsedTime(state, ageS);
    return state;
}

TxPowerState txPower(int8_t preferredDbm) {
    return {.initialized = true, .preferredDbm = preferredDbm, .confirmedReports = 0};
}

void confirmReports(TxPowerState &state, int count, int8_t rssiDbm) {
    for (int i = 0; i < count; i++) {
        recordTxResult(state, true, state.preferredDbm, true, rssiDbm, TX_CONFIG);
    }
}

// Bosch datasheet example values for temperature and pressure; typical humidity trimming values.
Bme280Calibration calibration() {
    Bme280Calibration c = {};
    c.t1 = 27504, c.t2 = 26435, c.t3 = -1000;
    c.p1 = 36477, c.p2 = -10685, c.p3 = 3024, c.p4 = 2855, c.p5 = 140;
    c.p6 = -7, c.p7 = 15500, c.p8 = -14600, c.p9 = 6000;
    c.h1 = 75, c.h2 = 370, c.h3 = 0, c.h4 = 313, c.h5 = 50, c.h6 = 30;
    return c;
}

// Independent floating point formula from the datasheet appendix.
double referenceHumidity(const Bme280Calibration &c, int32_t adcH, int32_t tFine) {
    double v = tFine - 76800.0;
    v = (adcH - (c.h4 * 64.0 + c.h5 / 16384.0 * v)) *
        (c.h2 / 65536.0 * (1.0 + c.h6 / 67108864.0 * v * (1.0 + c.h3 / 67108864.0 * v)));
    v = v * (1.0 - c.h1 * v / 524288.0);
    return v < 0 ? 0 : v > 100 ? 100 : v;
}
} // namespace

void setUp() {}
void tearDown() {}

void test_first_report_is_due_with_diagnostics() {
    const ReportState state = {};
    TEST_ASSERT_TRUE(isReportDue(state, BASE, CONFIG));
    TEST_ASSERT_TRUE(isDiagnosticsDue(state, CONFIG));
}

void test_stable_values_only_report_at_heartbeat() {
    TEST_ASSERT_FALSE(isReportDue(reported(3599), BASE, CONFIG));
    TEST_ASSERT_TRUE(isReportDue(reported(3600), BASE, CONFIG));
}

void test_each_quantity_triggers_a_report() {
    TEST_ASSERT_TRUE(isReportDue(reported(600), {21.4f, 40.0f, 1010.0f}, CONFIG));
    TEST_ASSERT_TRUE(isReportDue(reported(600), {21.0f, 37.5f, 1010.0f}, CONFIG));
    TEST_ASSERT_TRUE(isReportDue(reported(600), {21.0f, 40.0f, 1011.5f}, CONFIG));
    TEST_ASSERT_FALSE(isReportDue(reported(600), {21.2f, 41.0f, 1010.5f}, CONFIG));
}

void test_changes_are_rate_limited() {
    TEST_ASSERT_FALSE(isReportDue(reported(300), {25.0f, 60.0f, 1000.0f}, CONFIG));
}

void test_diagnostics_age_survives_climate_reports() {
    ReportState state = reported(21000);
    recordReportSuccess(state, BASE, false);
    TEST_ASSERT_FALSE(isDiagnosticsDue(state, CONFIG));
    addElapsedTime(state, 600);
    TEST_ASSERT_TRUE(isDiagnosticsDue(state, CONFIG));
}

void test_failures_back_off_and_recover() {
    ReportState state = reported(0);
    const uint32_t expected[] = {300, 600, 1200, 2400, 3600, 3600};
    for (uint32_t seconds : expected) {
        recordReportFailure(state);
        TEST_ASSERT_EQUAL_UINT32(seconds, nextSleepSeconds(state, CONFIG));
        TEST_ASSERT_TRUE(isReportDue(state, BASE, CONFIG));
    }
    for (int i = 0; i < 300; i++) {
        recordReportFailure(state);
    }
    TEST_ASSERT_EQUAL_UINT32(3600, nextSleepSeconds(state, CONFIG));
    recordReportSuccess(state, BASE, false);
    TEST_ASSERT_EQUAL_UINT32(300, nextSleepSeconds(state, CONFIG));
}

void test_backoff_never_shortens_a_long_measure_interval() {
    ReportPolicyConfig config = CONFIG;
    config.measureIntervalS = 7200;
    ReportState state = reported(0);
    recordReportFailure(state);
    recordReportFailure(state);
    TEST_ASSERT_EQUAL_UINT32(7200, nextSleepSeconds(state, config));
}

void test_bme280_datasheet_example() {
    const Bme280Calibration c = calibration();
    const int32_t tFine = bme280FineTemperature(c, 519888);
    TEST_ASSERT_FLOAT_WITHIN(0.005f, 25.08f, bme280TemperatureC(tFine));
    TEST_ASSERT_FLOAT_WITHIN(0.01f, 1006.53f, bme280PressureHpa(c, 415148, tFine));
}

void test_bme280_humidity_matches_reference() {
    const Bme280Calibration c = calibration();
    const int32_t temperatures[] = {380000, 519888, 600000};
    for (int32_t adcT : temperatures) {
        const int32_t tFine = bme280FineTemperature(c, adcT);
        for (int32_t adcH = 20000; adcH <= 45000; adcH += 1000) {
            TEST_ASSERT_FLOAT_WITHIN(0.05f, static_cast<float>(referenceHumidity(c, adcH, tFine)),
                                     bme280HumidityPct(c, adcH, tFine));
        }
    }
}

void test_bme280_calibration_parsing() {
    uint8_t a[BME280_CALIB_A_LENGTH] = {};
    a[0] = 0x70, a[1] = 0x6B; // 27504
    a[4] = 0x18, a[5] = 0xFC; // -1000
    a[25] = 75;
    const uint8_t b[BME280_CALIB_B_LENGTH] = {0x72, 0x01, 0, 0x13, 0x29, 0x03, 0x1E};
    Bme280Calibration c = bme280ParseCalibration(a, b);
    TEST_ASSERT_EQUAL(27504, c.t1);
    TEST_ASSERT_EQUAL(-1000, c.t3);
    TEST_ASSERT_EQUAL(75, c.h1);
    TEST_ASSERT_EQUAL(370, c.h2);
    TEST_ASSERT_EQUAL(313, c.h4);
    TEST_ASSERT_EQUAL(50, c.h5);
    TEST_ASSERT_EQUAL(30, c.h6);

    const uint8_t negative[BME280_CALIB_B_LENGTH] = {0, 0, 0, 0xFF, 0xEF, 0xFF, 0xFF};
    c = bme280ParseCalibration(a, negative);
    TEST_ASSERT_EQUAL(-1, c.h4);
    TEST_ASSERT_EQUAL(-2, c.h5);
    TEST_ASSERT_EQUAL(-1, c.h6);
}

void test_tx_power_starts_at_maximum() {
    TxPowerState state = {};
    TEST_ASSERT_EQUAL_INT8(20, startupTxPower(state, TX_CONFIG));
}

void test_tx_power_keeps_learned_value_at_startup() {
    TxPowerState state = txPower(12);
    TEST_ASSERT_EQUAL_INT8(12, startupTxPower(state, TX_CONFIG));
}

void test_unconfirmed_report_raises_tx_power_one_step() {
    TxPowerState state = txPower(8);
    recordTxResult(state, false, 8, true, STRONG_RSSI_DBM, TX_CONFIG);
    TEST_ASSERT_EQUAL_INT8(12, state.preferredDbm);
}

// The stack rejoins at 20 dBm, so the power in use can be higher than the learned one.
void test_unconfirmed_report_never_lowers_the_power_in_use() {
    TxPowerState state = txPower(8);
    recordTxResult(state, false, 20, true, STRONG_RSSI_DBM, TX_CONFIG);
    TEST_ASSERT_EQUAL_INT8(20, state.preferredDbm);
}

void test_strong_link_lowers_tx_power_after_ten_confirmed_reports() {
    TxPowerState state = txPower(20);
    confirmReports(state, 9, STRONG_RSSI_DBM);
    TEST_ASSERT_EQUAL_INT8(20, state.preferredDbm);
    confirmReports(state, 1, STRONG_RSSI_DBM);
    TEST_ASSERT_EQUAL_INT8(16, state.preferredDbm);
    confirmReports(state, 100, STRONG_RSSI_DBM);
    TEST_ASSERT_EQUAL_INT8(8, state.preferredDbm);
}

void test_weak_link_uses_maximum_tx_power_even_when_confirmed() {
    TxPowerState state = txPower(8);
    confirmReports(state, 1, WEAK_RSSI_DBM);
    TEST_ASSERT_EQUAL_INT8(20, state.preferredDbm);
    confirmReports(state, 100, WEAK_RSSI_DBM);
    TEST_ASSERT_EQUAL_INT8(20, state.preferredDbm);
}

void test_unknown_signal_strength_does_not_lower_tx_power() {
    TxPowerState state = txPower(16);
    for (int i = 0; i < 20; i++) {
        recordTxResult(state, true, 16, false, 0, TX_CONFIG);
    }
    TEST_ASSERT_EQUAL_INT8(16, state.preferredDbm);
}

void test_failed_join_selects_maximum_tx_power() {
    TxPowerState state = txPower(8);
    recordTxJoinFailure(state, TX_CONFIG);
    TEST_ASSERT_EQUAL_INT8(20, startupTxPower(state, TX_CONFIG));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_first_report_is_due_with_diagnostics);
    RUN_TEST(test_stable_values_only_report_at_heartbeat);
    RUN_TEST(test_each_quantity_triggers_a_report);
    RUN_TEST(test_changes_are_rate_limited);
    RUN_TEST(test_diagnostics_age_survives_climate_reports);
    RUN_TEST(test_failures_back_off_and_recover);
    RUN_TEST(test_backoff_never_shortens_a_long_measure_interval);
    RUN_TEST(test_bme280_datasheet_example);
    RUN_TEST(test_bme280_humidity_matches_reference);
    RUN_TEST(test_bme280_calibration_parsing);
    RUN_TEST(test_tx_power_starts_at_maximum);
    RUN_TEST(test_tx_power_keeps_learned_value_at_startup);
    RUN_TEST(test_unconfirmed_report_raises_tx_power_one_step);
    RUN_TEST(test_unconfirmed_report_never_lowers_the_power_in_use);
    RUN_TEST(test_strong_link_lowers_tx_power_after_ten_confirmed_reports);
    RUN_TEST(test_weak_link_uses_maximum_tx_power_even_when_confirmed);
    RUN_TEST(test_unknown_signal_strength_does_not_lower_tx_power);
    RUN_TEST(test_failed_join_selects_maximum_tx_power);
    return UNITY_END();
}
