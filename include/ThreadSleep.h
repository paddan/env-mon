#pragma once

#include <measurement.h>

namespace ThreadSleep {
void prepareButton();
void beforeNetwork(const ClimateSample &sample);
void begin();
void poll(const ClimateSample &sample, bool buttonPressed);
void retryLater();
} // namespace ThreadSleep
