#pragma once

#include "report_policy.h"
#include <algorithm>

// Leave time to reattach and resume CASE before the negotiated subscription expires, plus 1 % because an RC oscillator
// times deep sleep.
// Existing subscriptions can have shorter intervals than newly negotiated ones.
inline uint32_t threadRefreshIntervalS(uint32_t maxIntervalS, uint32_t timeoutS, uint32_t heartbeatS) {
    const uint32_t reserve = std::min(maxIntervalS / 2, timeoutS + 5 + maxIntervalS / 100);
    const uint32_t limit = maxIntervalS - reserve;
    return std::min(limit, heartbeatS);
}

// Return zero to start Thread now. Cap even a normal five-minute sleep at the refresh deadline.
inline uint32_t threadIdleSleepS(const ReportState &state, const ClimateSample &sample, const ReportPolicyConfig &config,
                                 uint32_t refreshS) {
    if (state.reportAgeS >= refreshS || isReportDue(state, sample, config)) {
        return 0;
    }
    const uint32_t remainingS = refreshS - state.reportAgeS;
    return std::min(remainingS, config.measureIntervalS);
}

// An idle wakeup lasts well under a second. Rounding down would never count it.
inline uint32_t secondsRoundedUp(uint32_t ms) {
    return ms / 1000 + (ms % 1000 != 0);
}

// A controller that stays silent while another one gets its reports must not keep the radio on at every report. Stop
// waiting for it after three misses, but give it a full chance every eighth time.
inline bool shouldAwaitController(uint8_t misses) {
    return misses < 3 || misses % 8 == 0;
}

inline uint8_t controllerMisses(uint8_t misses, bool active) {
    if (active) {
        return 0;
    }
    return misses == UINT8_MAX ? 8 : misses + 1;
}

struct ThreadTimeouts {
    uint32_t settleMs;
    uint32_t contactMs; // to reach a controller
    uint32_t reportMs;  // to finish the reports once a controller has been reached
    uint32_t joinMs;
};

struct ThreadStatus {
    bool paired;
    bool commissioning;        // window open or pairing in progress
    bool pairing;              // a controller is pairing right now
    bool contacted;            // a controller has been reached, so reports are on their way
    bool reportsSettled;       // subscriptions are active and nothing is waiting to be sent
    bool awaitingSubscription; // a newly paired controller has not subscribed yet
    bool buttonPressed;
};

struct ThreadAwakeState {
    bool paired;
    bool commissioning;
    bool pairing;
    bool awaitingSubscription;
    bool settled;
    uint32_t awakeSinceMs;
    uint32_t settledSinceMs;
};

enum class ThreadAction { Wait, SleepAfterReport, RetryLater, GiveUpPairing };

inline void restartThreadDeadline(ThreadAwakeState &state, uint32_t nowMs) {
    state.awakeSinceMs = nowMs;
    state.settled = false;
}

// Decides when a device on battery has finished its work with the radio on.
inline ThreadAction nextThreadAction(ThreadAwakeState &state, const ThreadStatus &status, uint32_t nowMs,
                                     const ThreadTimeouts &timeouts) {
    // Pairing can take longer than a whole report, so each phase gets its own deadline. A window that closes on an
    // unpaired board does not extend the join timeout.
    const bool phaseChanged = status.commissioning != state.commissioning ||
                              status.awaitingSubscription != state.awaitingSubscription;
    if (status.paired != state.paired || status.pairing != state.pairing || (status.paired && phaseChanged)) {
        restartThreadDeadline(state, nowMs);
    }
    state.paired = status.paired;
    state.commissioning = status.commissioning;
    state.pairing = status.pairing;
    state.awaitingSubscription = status.awaitingSubscription;
    const uint32_t awakeMs = nowMs - state.awakeSinceMs;
    if (!status.paired || status.commissioning) {
        state.settled = false;
        // Matter ends a stalled attempt itself, so it is safe to wait for one in progress.
        return !status.pairing && awakeMs >= timeouts.joinMs ? ThreadAction::GiveUpPairing : ThreadAction::Wait;
    }
    if (!status.reportsSettled || status.awaitingSubscription) {
        state.settled = false;
    } else if (!state.settled) {
        state.settled = true;
        state.settledSinceMs = nowMs;
    } else if (nowMs - state.settledSinceMs >= timeouts.settleMs && !status.buttonPressed) {
        return ThreadAction::SleepAfterReport;
    }
    const uint32_t limitMs = status.awaitingSubscription ? timeouts.joinMs
                             : status.contacted          ? timeouts.reportMs
                                                         : timeouts.contactMs;
    return awakeMs >= limitMs ? ThreadAction::RetryLater : ThreadAction::Wait;
}
