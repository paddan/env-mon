#pragma once

// Bluetooth shares the radio, so a scan can miss every Thread network. Scan
// once more before answering the phone. One pass takes about 5 seconds, and
// Matter tells the phone to allow 10 seconds.
class ThreadScanRetry {
  public:
    // Call for each network found, and with false when the scan is complete.
    // Returns true when a new scan has started and the result must be withheld.
    template <typename Scan>
    bool repeat(bool network, Scan scan) {
        const bool empty = !network && !found && !repeated;
        found |= network;
        repeated |= empty;
        return empty && scan();
    }

  private:
    bool found = false;
    bool repeated = false;
};
