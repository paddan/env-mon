#pragma once

#include <stdint.h>

// Decides the Zigbee transmit power. Free of hardware dependencies so it can be tested on the host.

struct TxPowerConfig {
    int8_t minDbm;
    int8_t maxDbm;
    int8_t stepDbm;
    uint8_t confirmedReportCount;
    int8_t weakRssiDbm; // below this the link has no margin to spare, so full power is used
};

// Kept in RTC memory between deep sleeps. Zero-initialised means "nothing learned yet".
struct TxPowerState {
    bool initialized;
    int8_t preferredDbm;
    uint8_t confirmedReports;
};

inline int8_t clampTxPower(int valueDbm, const TxPowerConfig &config) {
    return static_cast<int8_t>(valueDbm < config.minDbm ? config.minDbm : valueDbm > config.maxDbm ? config.maxDbm : valueDbm);
}

// Full power until the link has proven to be strong: a lost frame costs far more than the extra transmit current.
inline int8_t startupTxPower(TxPowerState &state, const TxPowerConfig &config) {
    if (!state.initialized) {
        state = {true, config.maxDbm, 0};
    }
    state.preferredDbm = clampTxPower(state.preferredDbm, config);
    return state.preferredDbm;
}

inline void recordTxJoinFailure(TxPowerState &state, const TxPowerConfig &config) {
    state = {true, config.maxDbm, 0};
}

// currentDbm is the power the report was sent with. The stack rejoins at its own power, so it can differ from the
// learned one.
inline void recordTxResult(TxPowerState &state, bool confirmed, int8_t currentDbm, bool rssiValid, int8_t rssiDbm,
                           const TxPowerConfig &config) {
    if (rssiValid && rssiDbm < config.weakRssiDbm) {
        state = {true, config.maxDbm, 0};
        return;
    }
    if (!confirmed) {
        const int8_t baseDbm = currentDbm > state.preferredDbm ? currentDbm : state.preferredDbm;
        state = {true, clampTxPower(baseDbm + config.stepDbm, config), 0};
        return;
    }
    if (rssiValid && state.preferredDbm > config.minDbm && ++state.confirmedReports >= config.confirmedReportCount) {
        state.confirmedReports = 0;
        state.preferredDbm = clampTxPower(state.preferredDbm - config.stepDbm, config);
    }
}
