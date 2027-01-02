# Why pairing with iPhone fails

Written 2026-12-31, updated 2027-01-01. Applies to both Thread builds.

## Conclusion

There was a bug on EnvMon's side, and it is now fixed in the code. When the phone asks EnvMon to scan for Thread networks and the scan finds nothing, EnvMon responds with an error instead of an empty list. The pairing is then aborted.

The bug explains two of the failed attempts on 2026-12-30. It was still in the firmware and could strike again whenever a scan missed the network.

**Pairing succeeded on the first attempt on 2027-01-01** with the fixed firmware and Multicast to Unicast turned off in UniFi. The board was connected to Thread about 15 seconds after the phone made contact. The log does not show whether the new rescan was needed, so it is not possible to say which of the changes made the difference.

## What happens

1. The phone connects over Bluetooth and asks EnvMon to scan for Thread networks.
2. Bluetooth and Thread share a single radio in the ESP32-C6. Even the successful scans in the log got only one response each, so the margin is small.
3. If the scan finds no network, the Matter library requests 0 bytes of memory for the empty list. In ESP-IDF this returns a null value, which Matter interprets as being out of memory.
4. The phone receives an error code instead of a list, and the Bluetooth connection is closed.

The log from 2026-12-30 shows this twice, at 09:20:28 and 09:22:15:

```text
09:22:10  the phone reads information from EnvMon
09:22:15  Adding response failed: b. Returning failure instead.
09:22:15  Cluster=0x0000_0031 Command=0x0000_0000 status 0x01
09:22:15  ble_gap_terminate() failed: 48
```

`b` means out of memory and `0x31`/`0x00` is the network scan. EnvMon had over 80 kB free in the measurement shortly afterwards. I have followed the same path in the machine code of the built firmware, and it returns exactly error code `b` when the list is empty.

The bug is still present in [Matter's current source code](https://github.com/project-chip/connectedhomeip/blob/master/src/app/clusters/network-commissioning/ThreadScanResponse.cpp). I do not know how Eve has solved it in its firmware.

## What I have changed

- **An empty scan is repeated once** before the phone gets a response. Two scans take about 10 seconds, which is the time EnvMon states to the phone.
- **An empty list is sent as an empty list**, not as an error. How the iPhone reacts to an empty list has not been tested.

The changes are in `src/MatterThread.cpp`, `platformio.ini` and `lib/report-policy/include/thread_scan_retry.h`, with tests in `test/test_native/test_main.cpp`.

| Check | Result |
|---|---|
| Tests on the computer | 44 of 44 passed, 3 of them new |
| Build, regular Thread and battery | Both completed |
| The change is used in the built firmware | Confirmed in both builds |
| Simulation of the scan with the real code | 5 of 5 cases correct |
| Pairing with iPhone | Succeeded 2027-01-01, before the change that turns off Wi-Fi |
| Pairing with Wi-Fi turned off | **Not tested** |

## Steps

1. Unplug the ahora-link board and connect EnvMon over USB.
2. Upload the battery build:

   ```sh
   pio run -e esp32c6_matter_thread_battery -t upload
   ```

3. Remove the old EnvMon device in Home Assistant if it is still there. Then press RESET three times as described in the README.
4. Turn Wi-Fi off and on again on the phone, and keep the screen on.
5. Start `pio device monitor -b 115200` and pair using the existing label. It is still valid.

Leave USB connected during the first attempt. The board then does not sleep and any errors show up in the log.

## If it still fails

| In the log | Meaning |
|---|---|
| `Adding response failed: b` | The scan bug is still there and my fix is not enough. |
| `Msg Retransmission ... failure` and `CASESession timed out` | EnvMon has joined Thread but gets no response from the phone. See README, "Pairing stops after Bluetooth". |
| `Cannot start Thread event loop` | Thread did not start on the board. |
| None of these, and the phone gives up immediately | EnvMon probably found no Thread network. Move the board closer to a border router. |

The attempts at 10:27–10:33 on 2026-12-30 were of the second kind. Thread was connected, but the phone did not respond over IPv6 until its Wi-Fi had been restarted. That is a different fault, and this change does not affect it.

## Other things I found

- **Wi-Fi started even though the build only uses Thread.** It has been turned off since 2027-01-01. Neither the report time nor the number of retransmissions changed, so Wi-Fi was not the cause of them. An already paired board reconnects as before, but a new pairing has not been tested.
- **Boards from the same batch get the same Matter discriminator.** The discriminator is derived from a part of the address that is the same on the boards. The phone may therefore choose the wrong board if two are in pairing mode at the same time. Keep only one at a time in that mode. A fix would invalidate labels that have already been printed.
- **The battery build may go to sleep too early.** If the iPhone itself starts subscribing to values before Home Assistant has been added, the board may fall asleep midway. I have not seen this happen, and it cannot happen with USB connected to the computer.
- **The cause of the Thread startup failure on 2026-12-30.** The battery build stores that the board is an end device. At the next start the library tries to make it a router, fails and skips the rest of the Thread startup. The fallback start that was added the same day handles this.
