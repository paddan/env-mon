#pragma once

#include <stdint.h>

// RESET cuts power to the core. Store only an unfinished sequence, never a
// pending factory reset. A complete boot or other reset cause cancels it.
template <typename Storage, typename Wait>
bool pairingResetRequested(Storage &storage, bool powerOn, Wait wait) {
    constexpr char key[] = "resetCount";
    const uint8_t previous = storage.getUChar(key, 0);
    if (!powerOn || previous >= 2) {
        const bool cleared = !previous || storage.remove(key);
        return powerOn && previous == 2 && cleared;
    }
    if (!storage.putUChar(key, previous + 1)) {
        return false;
    }
    wait(2500);
    storage.remove(key);
    return false;
}
