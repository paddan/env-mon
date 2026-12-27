#pragma once

#include <math.h>
#include <stdint.h>

// Decides when the radio is worth starting. Free of hardware dependencies so it can be tested on the host.

struct ClimateSample {
    float temperatureC;
    float humidityPct;
    float pressureHpa;
};

struct ReportPolicyConfig {
    uint32_t measureIntervalS;
    uint32_t minReportIntervalS;
    uint32_t heartbeatIntervalS;
    uint32_t diagnosticsIntervalS;
    uint32_t maxRetryIntervalS;
    float temperatureDeltaC;
    float humidityDeltaPct;
    float pressureDeltaHpa;
};

// Kept in RTC memory between deep sleeps. Zero-initialised means "nothing reported yet".
struct ReportState {
    bool hasReport;
    uint8_t failures;
    uint32_t reportAgeS;
    uint32_t diagnosticsAgeS;
    ClimateSample lastReported;
};

inline bool isReportDue(const ReportState &state, const ClimateSample &sample, const ReportPolicyConfig &config) {
    // After a failure the retry interval has already been spent sleeping, so try again right away.
    if (!state.hasReport || state.failures > 0 || state.reportAgeS >= config.heartbeatIntervalS) {
        return true;
    }
    if (state.reportAgeS < config.minReportIntervalS) {
        return false;
    }
    return fabsf(sample.temperatureC - state.lastReported.temperatureC) >= config.temperatureDeltaC ||
           fabsf(sample.humidityPct - state.lastReported.humidityPct) >= config.humidityDeltaPct ||
           fabsf(sample.pressureHpa - state.lastReported.pressureHpa) >= config.pressureDeltaHpa;
}

inline bool isDiagnosticsDue(const ReportState &state, const ReportPolicyConfig &config) {
    return !state.hasReport || state.diagnosticsAgeS >= config.diagnosticsIntervalS;
}

inline void recordReportSuccess(ReportState &state, const ClimateSample &sample, bool includedDiagnostics) {
    state.hasReport = true;
    state.failures = 0;
    state.reportAgeS = 0;
    state.lastReported = sample;
    if (includedDiagnostics) {
        state.diagnosticsAgeS = 0;
    }
}

inline void recordReportFailure(ReportState &state) {
    if (state.failures < UINT8_MAX) {
        state.failures++;
    }
}

inline void addElapsedTime(ReportState &state, uint32_t seconds) {
    state.reportAgeS += seconds;
    state.diagnosticsAgeS += seconds;
}

// Normal interval, doubled for every consecutive failure after the first and capped at maxRetryIntervalS.
inline uint32_t nextSleepSeconds(const ReportState &state, const ReportPolicyConfig &config) {
    uint32_t seconds = config.measureIntervalS;
    for (uint8_t i = 1; i < state.failures && seconds < config.maxRetryIntervalS; i++) {
        seconds *= 2;
    }
    if (state.failures > 1 && seconds > config.maxRetryIntervalS) {
        seconds = config.maxRetryIntervalS > config.measureIntervalS ? config.maxRetryIntervalS : config.measureIntervalS;
    }
    return seconds;
}
