#include <bme280_compensation.h>
#include <report_policy.h>
#include <thread_sleep_policy.h>
#include <reset_sequence.h>
#include <thread_scan_retry.h>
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
constexpr ThreadTimeouts THREAD_TIMEOUTS = {.settleMs = 1000, .contactMs = 15000, .reportMs = 30000, .joinMs = 180000};
constexpr ThreadStatus THREAD_WAITING = {.paired = true, .contacted = true};
constexpr ThreadStatus THREAD_AWAITING = {.paired = true, .awaitingSubscription = true};
constexpr ThreadStatus THREAD_SETTLED = {.paired = true, .reportsSettled = true};

void assertAction(ThreadAction expected, ThreadAwakeState &state, const ThreadStatus &status, uint32_t nowMs) {
    TEST_ASSERT_EQUAL(static_cast<int>(expected), static_cast<int>(nextThreadAction(state, status, nowMs, THREAD_TIMEOUTS)));
}
} // namespace

void setUp() {}
void tearDown() {}

void test_invalid_readings_are_rejected_before_protocol_conversion() {
    TEST_ASSERT_TRUE(isValidClimate({-40.0f, 0.0f, 300.0f}));
    TEST_ASSERT_TRUE(isValidClimate({85.0f, 100.0f, 1100.0f}));
    TEST_ASSERT_FALSE(isValidClimate({NAN, 40.0f, 1010.0f}));
    TEST_ASSERT_FALSE(isValidClimate({21.0f, NAN, 1010.0f}));
    TEST_ASSERT_FALSE(isValidClimate({21.0f, 40.0f, NAN}));
    TEST_ASSERT_FALSE(isValidClimate({85.1f, 40.0f, 1010.0f}));
    TEST_ASSERT_FALSE(isValidClimate({21.0f, -0.1f, 1010.0f}));
    TEST_ASSERT_FALSE(isValidClimate({21.0f, 40.0f, 299.0f}));
}

void test_battery_estimate_is_bounded() {
    TEST_ASSERT_EQUAL_UINT8(0, batteryPercentFromVoltage(2.9f));
    TEST_ASSERT_EQUAL_UINT8(50, batteryPercentFromVoltage(3.6f));
    TEST_ASSERT_EQUAL_UINT8(100, batteryPercentFromVoltage(4.3f));
}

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

void test_thread_refresh_reserves_time_to_reconnect() {
    // 35 s to reconnect and 36 s (1 %) for the drift of the RC oscillator that times deep sleep.
    TEST_ASSERT_EQUAL_UINT32(3529, threadRefreshIntervalS(3600, 30, 3600));
    TEST_ASSERT_EQUAL_UINT32(1800, threadRefreshIntervalS(3600, 30, 1800));
    TEST_ASSERT_EQUAL_UINT32(30, threadRefreshIntervalS(60, 30, 3600));
    TEST_ASSERT_EQUAL_UINT32(1, threadRefreshIntervalS(1, 30, 3600));
}

void test_thread_stable_values_wake_before_the_subscription_expires() {
    ReportState state = reported(0);
    const uint32_t deadline = threadRefreshIntervalS(3600, 30, 3600);
    for (int i = 0; i < 11; ++i) {
        const uint32_t seconds = threadIdleSleepS(state, BASE, CONFIG, deadline);
        TEST_ASSERT_EQUAL_UINT32(300, seconds);
        addElapsedTime(state, seconds);
    }
    TEST_ASSERT_EQUAL_UINT32(229, threadIdleSleepS(state, BASE, CONFIG, deadline));
    addElapsedTime(state, 229);
    TEST_ASSERT_EQUAL_UINT32(0, threadIdleSleepS(state, BASE, CONFIG, deadline));
    TEST_ASSERT_EQUAL_UINT32(0, threadIdleSleepS(reported(30), BASE, CONFIG, 30));
}

void test_thread_starts_radio_on_changes_and_after_failed_reports() {
    const ClimateSample changed = {22.0f, 40.0f, 1010.0f};
    TEST_ASSERT_EQUAL_UINT32(0, threadIdleSleepS({}, BASE, CONFIG, 3600));
    TEST_ASSERT_EQUAL_UINT32(300, threadIdleSleepS(reported(300), changed, CONFIG, 3600));
    TEST_ASSERT_EQUAL_UINT32(0, threadIdleSleepS(reported(600), changed, CONFIG, 3600));
    ReportState state = reported(300);
    recordReportFailure(state);
    TEST_ASSERT_EQUAL_UINT32(0, threadIdleSleepS(state, BASE, CONFIG, 3600));
}

// An idle wakeup lasts well under a second, so rounding down would never count it.
void test_short_awake_time_is_counted() {
    TEST_ASSERT_EQUAL_UINT32(0, secondsRoundedUp(0));
    TEST_ASSERT_EQUAL_UINT32(1, secondsRoundedUp(400));
    TEST_ASSERT_EQUAL_UINT32(1, secondsRoundedUp(1000));
    TEST_ASSERT_EQUAL_UINT32(2, secondsRoundedUp(1001));
    TEST_ASSERT_EQUAL_UINT32(4294968, secondsRoundedUp(UINT32_MAX));
}

void test_thread_sleeps_once_reports_stay_settled() {
    ThreadAwakeState state = {.paired = true};
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 5000);
    assertAction(ThreadAction::Wait, state, THREAD_SETTLED, 6000);
    // New reports in the queue start the settling time over.
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 6500);
    assertAction(ThreadAction::Wait, state, THREAD_SETTLED, 7000);
    assertAction(ThreadAction::Wait, state, THREAD_SETTLED, 7999);
    assertAction(ThreadAction::SleepAfterReport, state, THREAD_SETTLED, 8000);
}

void test_thread_retries_later_when_no_report_gets_through() {
    ThreadAwakeState state = {.paired = true, .awakeSinceMs = 2000};
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 31999);
    assertAction(ThreadAction::RetryLater, state, THREAD_WAITING, 32000);
}

void test_thread_gives_up_sooner_when_no_controller_answers() {
    const ThreadStatus silent = {.paired = true};
    ThreadAwakeState state = {.paired = true, .awakeSinceMs = 2000};
    assertAction(ThreadAction::Wait, state, silent, 16999);
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 17000);
    assertAction(ThreadAction::RetryLater, state, silent, 17000);
}

void test_thread_waits_for_a_held_button_before_sleeping() {
    ThreadAwakeState state = {.paired = true};
    ThreadStatus held = THREAD_SETTLED;
    held.buttonPressed = true;
    assertAction(ThreadAction::Wait, state, held, 1000);
    assertAction(ThreadAction::Wait, state, held, 4000);
    assertAction(ThreadAction::SleepAfterReport, state, THREAD_SETTLED, 4050);
}

void test_thread_gives_up_pairing_after_the_join_timeout() {
    ThreadAwakeState state = {};
    const ThreadStatus unpaired = {.commissioning = true};
    assertAction(ThreadAction::Wait, state, unpaired, 179999);
    assertAction(ThreadAction::GiveUpPairing, state, unpaired, 180000);
}

void test_thread_open_commissioning_window_delays_sleep() {
    ThreadAwakeState state = {.paired = true};
    ThreadStatus sharing = THREAD_SETTLED;
    sharing.commissioning = true;
    assertAction(ThreadAction::Wait, state, sharing, 1000);
    assertAction(ThreadAction::Wait, state, sharing, 60000);
}

void test_thread_deadline_restarts_when_the_first_fabric_is_added() {
    ThreadAwakeState state = {};
    assertAction(ThreadAction::Wait, state, {.commissioning = true}, 170000);
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 171000);
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 200999);
    assertAction(ThreadAction::RetryLater, state, THREAD_WAITING, 201000);
}

// An iPhone pairs the board first and then opens a window for Home Assistant. That took almost a minute when logged,
// so a deadline that starts with the first fabric runs out before Home Assistant has subscribed.
void test_thread_slow_pairing_leaves_time_to_subscribe() {
    ThreadAwakeState state = {};
    assertAction(ThreadAction::Wait, state, {.commissioning = true}, 30000);
    assertAction(ThreadAction::Wait, state, {.paired = true, .commissioning = true}, 60000);
    assertAction(ThreadAction::Wait, state, THREAD_AWAITING, 91000);
    assertAction(ThreadAction::Wait, state, {.paired = true, .commissioning = true, .awaitingSubscription = true}, 94000);
    assertAction(ThreadAction::Wait, state, THREAD_AWAITING, 120000);
    assertAction(ThreadAction::Wait, state, THREAD_AWAITING, 299999);
    assertAction(ThreadAction::Wait, state, THREAD_SETTLED, 299999);
    assertAction(ThreadAction::SleepAfterReport, state, THREAD_SETTLED, 300999);
}

void test_thread_retries_later_when_a_new_controller_never_subscribes() {
    ThreadAwakeState state = {.paired = true, .commissioning = true};
    assertAction(ThreadAction::Wait, state, THREAD_AWAITING, 60000);
    assertAction(ThreadAction::Wait, state, THREAD_AWAITING, 239999);
    assertAction(ThreadAction::RetryLater, state, THREAD_AWAITING, 240000);
}

void test_thread_waits_for_a_new_controller_when_another_is_up_to_date() {
    ThreadAwakeState state = {.paired = true, .commissioning = true};
    ThreadStatus shared = THREAD_SETTLED;
    shared.awaitingSubscription = true;
    assertAction(ThreadAction::Wait, state, shared, 60000);
    assertAction(ThreadAction::Wait, state, shared, 90000);
    assertAction(ThreadAction::Wait, state, THREAD_SETTLED, 90050);
    assertAction(ThreadAction::SleepAfterReport, state, THREAD_SETTLED, 91050);
}

void test_thread_window_opened_late_gets_the_full_join_timeout() {
    ThreadAwakeState state = {.paired = true};
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 20000);
    assertAction(ThreadAction::Wait, state, {.paired = true, .commissioning = true}, 25000);
    assertAction(ThreadAction::Wait, state, {.paired = true, .commissioning = true}, 204999);
    assertAction(ThreadAction::GiveUpPairing, state, {.paired = true, .commissioning = true}, 205000);
}

void test_thread_does_not_sleep_during_a_pairing_attempt() {
    ThreadAwakeState state = {};
    assertAction(ThreadAction::Wait, state, {.commissioning = true}, 170000);
    assertAction(ThreadAction::Wait, state, {.commissioning = true, .pairing = true}, 171000);
    assertAction(ThreadAction::Wait, state, {.commissioning = true, .pairing = true}, 180000);
    assertAction(ThreadAction::Wait, state, {.commissioning = true, .pairing = true}, 400000);
}

// Phones retry on their own, so a failed attempt must not put the board to sleep for a day right away.
void test_thread_failed_pairing_leaves_time_for_another_attempt() {
    ThreadAwakeState state = {.commissioning = true, .pairing = true};
    assertAction(ThreadAction::Wait, state, {.commissioning = true, .pairing = true}, 239000);
    assertAction(ThreadAction::Wait, state, {.commissioning = true}, 240000);
    assertAction(ThreadAction::Wait, state, {.commissioning = true}, 419999);
    assertAction(ThreadAction::GiveUpPairing, state, {.commissioning = true}, 420000);
}

void test_thread_closed_window_does_not_keep_an_unpaired_board_awake() {
    ThreadAwakeState state = {};
    assertAction(ThreadAction::Wait, state, {.commissioning = true}, 170000);
    assertAction(ThreadAction::Wait, state, {}, 175000);
    assertAction(ThreadAction::GiveUpPairing, state, {}, 180000);
}

void test_thread_deadline_starts_when_usb_is_unplugged() {
    ThreadAwakeState state = {.paired = true};
    assertAction(ThreadAction::Wait, state, THREAD_SETTLED, 1000);
    restartThreadDeadline(state, 500000);
    assertAction(ThreadAction::Wait, state, THREAD_SETTLED, 500050);
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 500100);
    assertAction(ThreadAction::RetryLater, state, THREAD_WAITING, 530000);
}

void test_thread_deadline_survives_millis_wraparound() {
    ThreadAwakeState state = {.paired = true, .awakeSinceMs = UINT32_MAX - 999};
    assertAction(ThreadAction::Wait, state, THREAD_WAITING, 28999);
    assertAction(ThreadAction::RetryLater, state, THREAD_WAITING, 29000);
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

struct ResetStorage {
    uint8_t count = 0;
    bool writable = true;
    uint8_t getUChar(const char *, uint8_t) { return count; }
    bool putUChar(const char *, uint8_t n) {
        if (writable) count = n;
        return writable;
    }
    bool remove(const char *) { return putUChar("", 0); }
};

void test_reset_requires_three_interrupted_starts() {
    ResetStorage store;
    auto finish = [](uint32_t ms) { TEST_ASSERT_EQUAL(2500, ms); };
    TEST_ASSERT_FALSE(pairingResetRequested(store, true, finish));
    TEST_ASSERT_EQUAL(0, store.count);
    // Interrupt each of the first two boots before the counter is cleared.
    for (int i = 1; i <= 2; ++i) {
        try {
            pairingResetRequested(store, true, [](uint32_t) { throw 1; });
        } catch (int) {}
        TEST_ASSERT_EQUAL(i, store.count);
    }
    TEST_ASSERT_TRUE(pairingResetRequested(store, true, finish));
    TEST_ASSERT_EQUAL(0, store.count);
}

void test_reset_rejects_other_causes_and_storage_errors() {
    ResetStorage store{2};
    auto finish = [](uint32_t) {};
    TEST_ASSERT_FALSE(pairingResetRequested(store, false, finish));
    TEST_ASSERT_EQUAL(0, store.count);
    store = {2, false};
    TEST_ASSERT_FALSE(pairingResetRequested(store, true, finish));
    store = {255};
    TEST_ASSERT_FALSE(pairingResetRequested(store, true, finish));
}

void test_thread_silent_controller_is_awaited_less_often() {
    uint8_t misses = 0;
    int awaited = 0;
    for (int report = 0; report < 24; report++) {
        awaited += shouldAwaitController(misses);
        misses = controllerMisses(misses, false);
    }
    TEST_ASSERT_EQUAL(5, awaited); // the first three, then the ninth and the seventeenth
    TEST_ASSERT_TRUE(shouldAwaitController(controllerMisses(misses, true)));
    TEST_ASSERT_FALSE(shouldAwaitController(controllerMisses(UINT8_MAX, false) + 1));
}

void test_empty_thread_scan_is_repeated_once() {
    ThreadScanRetry retry;
    int scans = 0;
    auto scan = [&] { return ++scans > 0; };
    TEST_ASSERT_TRUE(retry.repeat(false, scan));
    TEST_ASSERT_FALSE(retry.repeat(false, scan));
    TEST_ASSERT_EQUAL(1, scans);
}

void test_thread_scan_with_a_network_is_not_repeated() {
    ThreadScanRetry retry;
    auto scan = [] { TEST_FAIL(); return true; };
    TEST_ASSERT_FALSE(retry.repeat(true, scan));
    TEST_ASSERT_FALSE(retry.repeat(false, scan));
}

void test_thread_scan_is_answered_when_a_repeat_cannot_start() {
    ThreadScanRetry retry;
    TEST_ASSERT_FALSE(retry.repeat(false, [] { return false; }));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_reset_requires_three_interrupted_starts);
    RUN_TEST(test_reset_rejects_other_causes_and_storage_errors);
    RUN_TEST(test_invalid_readings_are_rejected_before_protocol_conversion);
    RUN_TEST(test_battery_estimate_is_bounded);
    RUN_TEST(test_first_report_is_due_with_diagnostics);
    RUN_TEST(test_stable_values_only_report_at_heartbeat);
    RUN_TEST(test_each_quantity_triggers_a_report);
    RUN_TEST(test_changes_are_rate_limited);
    RUN_TEST(test_diagnostics_age_survives_climate_reports);
    RUN_TEST(test_failures_back_off_and_recover);
    RUN_TEST(test_backoff_never_shortens_a_long_measure_interval);
    RUN_TEST(test_thread_refresh_reserves_time_to_reconnect);
    RUN_TEST(test_thread_stable_values_wake_before_the_subscription_expires);
    RUN_TEST(test_thread_starts_radio_on_changes_and_after_failed_reports);
    RUN_TEST(test_short_awake_time_is_counted);
    RUN_TEST(test_thread_sleeps_once_reports_stay_settled);
    RUN_TEST(test_thread_retries_later_when_no_report_gets_through);
    RUN_TEST(test_thread_gives_up_sooner_when_no_controller_answers);
    RUN_TEST(test_thread_waits_for_a_held_button_before_sleeping);
    RUN_TEST(test_thread_gives_up_pairing_after_the_join_timeout);
    RUN_TEST(test_thread_open_commissioning_window_delays_sleep);
    RUN_TEST(test_thread_deadline_restarts_when_the_first_fabric_is_added);
    RUN_TEST(test_thread_slow_pairing_leaves_time_to_subscribe);
    RUN_TEST(test_thread_retries_later_when_a_new_controller_never_subscribes);
    RUN_TEST(test_thread_waits_for_a_new_controller_when_another_is_up_to_date);
    RUN_TEST(test_thread_window_opened_late_gets_the_full_join_timeout);
    RUN_TEST(test_thread_does_not_sleep_during_a_pairing_attempt);
    RUN_TEST(test_thread_failed_pairing_leaves_time_for_another_attempt);
    RUN_TEST(test_thread_closed_window_does_not_keep_an_unpaired_board_awake);
    RUN_TEST(test_thread_deadline_starts_when_usb_is_unplugged);
    RUN_TEST(test_thread_deadline_survives_millis_wraparound);
    RUN_TEST(test_thread_silent_controller_is_awaited_less_often);
    RUN_TEST(test_bme280_datasheet_example);
    RUN_TEST(test_empty_thread_scan_is_repeated_once);
    RUN_TEST(test_thread_scan_with_a_network_is_not_repeated);
    RUN_TEST(test_thread_scan_is_answered_when_a_repeat_cannot_start);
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
