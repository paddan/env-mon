#pragma once

#include "BoardConfig.h"
#include <report_policy.h>

constexpr ReportPolicyConfig REPORT_POLICY = {
    .measureIntervalS = MONITOR_MEASURE_INTERVAL_S,
    .minReportIntervalS = MONITOR_REPORT_MIN_INTERVAL_S,
    .heartbeatIntervalS = MONITOR_REPORT_HEARTBEAT_S,
    .diagnosticsIntervalS = MONITOR_DIAGNOSTICS_INTERVAL_S,
    .maxRetryIntervalS = MONITOR_RETRY_MAX_INTERVAL_S,
    .temperatureDeltaC = MONITOR_REPORT_TEMP_DELTA_C,
    .humidityDeltaPct = MONITOR_REPORT_HUMIDITY_DELTA_PCT,
    .pressureDeltaHpa = MONITOR_REPORT_PRESSURE_DELTA_HPA,
};
