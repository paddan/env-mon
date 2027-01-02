# Low power consumption with Zigbee

The calculations here apply to Zigbee. See [Matter over Thread on battery](#matter-over-thread-on-battery) for the experimental Thread build.

Written 2026-12-27. Measured values for Zigbee added 2027-01-01. The changes are in `main`.

The goal is for the device to run for more than 1 year on battery without charging. The firmware has been tested on hardware and works. The current was measured on 2027-01-01: the log showed about 32 µA at rest, 38 ms per local measurement and 0.60 s per report with Zigbee. With these values and 3% self-discharge per month, 1000 mAh of usable capacity lasts just under 22 months at 24 reports per day. CurrentRanger's range switching makes the resting current uncertain; see the [measurement report](power-measurement-2027-01-01.md).

## Getting started on another computer

```sh
git switch main
git pull

brew install uv                                # uv is needed to install PlatformIO
uv tool install platformio --python 3.13
brew unlink platformio                         # only if Homebrew's platformio is installed
uv tool update-shell                           # adds ~/.local/bin to PATH, then open a new terminal

pio test -e native                             # logic tests on the computer
pio run -e esp32c6_zigbee_ed -t upload         # battery build
pio run -e esp32c6_zigbee_ed_debug -t upload   # logs and measures every 30 seconds (every 10 with USB), not for battery use
```

PlatformIO must run on Python 3.10–3.14. Homebrew's `platformio` used Python 3.15 when this was written and does not work with the pinned platform. That is why `uv` must be installed first. `pio system info` shows which Python is in use.

## What was drawing power

The findings come from reading the project's code and Arduino's Zigbee library 3.3.7.

| Finding | Fix |
| --- | --- |
| The radio started and joined the network every 30 seconds, even when nothing had changed | Measurement every 5 minutes with the radio off. The radio only starts when a report is needed |
| `Zigbee.begin()` itself waits for the reconnection. It was given a 120 s timeout, so the 15 s limit was never used | The 8 s timeout is passed to `Zigbee.begin()` |
| A missing network caused new attempts every cycle | The wait between attempts doubles, up to 1 hour |
| The device went to sleep right after setting the attributes, without knowing whether anything had been sent | Explicit reports. The device sleeps when the coordinator has acknowledged, or after 1.5 s |
| TX power was supposed to increase when joining was slow, but that code was never reached on reconnection | Power starts at maximum, is raised when a report is not acknowledged and lowered after ten acknowledged in a row if the signal is stronger than -75 dBm |
| After a USB connection to a computer the device stayed awake forever, even without the cable | It goes to sleep about 10 s after the cable is unplugged |
| Adafruit's BME280 library has over 100 ms of fixed delays at every start | Custom driver with the calibration in RTC memory. A measurement takes about 10 ms |
| Serial console and a 200 ms wait at every wake-up | The console only starts at power-on and on a button press |
| When not paired, the device searched for a network for 120 s every cycle | A new attempt once per day, or immediately on a button press |

The project also failed to build. `platformio.ini` pointed to pioarduino's moving `stable`, which is now Arduino 4.0, where the `esp_zb_*` API has been removed. The platform is therefore pinned to 55.03.37 (Arduino 3.3.7).

## How it works now

1. The timer wakes the device every 5 minutes. It reads the BME280 with the radio off.
2. If there is nothing to report, it goes back to sleep immediately.
3. Otherwise Zigbee starts, the report is sent and the device sleeps once it is acknowledged.

A report is sent when any of the following applies:

- the temperature has changed by at least 0.3 °C, the humidity by 2 percentage points or the air pressure by 1 hPa, but at most one report every 10 minutes
- 1 hour has passed since the last report
- the previous attempt failed

Battery, RSSI and TX power are included every 6 hours.

The button on `D2` (GPIO2) wakes the device from deep sleep. A short press sends a report immediately. Holding it for 3 seconds forgets the network and starts a new pairing.

When the device is connected to a computer over USB it does not sleep, but measures and reports every 10 seconds (`MONITOR_USB_MEASURE_INTERVAL_S`). The connection is detected at power-on, on a button press or at the next report. A charger or power bank is not detected, because the board has no pin that senses the USB voltage.

All values are settings in `include/BoardConfig.h` and can be changed with `build_flags` in `platformio.ini`.

## Measured consumption

Measured on 2027-01-01 on the battery build `esp32c6_zigbee_ed` with the XIAO's USB disconnected. CurrentRanger R3 logged for 20 minutes and captured two local measurements and two reports. The charge is corrected for the startup spikes at range switches; see the [measurement report](power-measurement-2027-01-01.md#zigbee).

| Item | Measured value | 24 reports/day | 144 reports/day |
| --- | ---: | ---: | ---: |
| Rest including voltage divider | 31.7 µA | 278 mAh/year | 278 mAh/year |
| Local measurements | 38 ms, 0.23 µAh | 22 mAh/year (264 per day) | 12 mAh/year (144 per day) |
| Reports | 0.60 s, 10.8 µAh | 95 mAh/year (24 per day) | 568 mAh/year (144 per day) |
| **Total** | | **about 395 mAh/year** (1.08 mAh/day) | **about 860 mAh/year** (2.35 mAh/day) |

The earlier estimate of about 620 mAh per year with stable values was based on 15 µA in deep sleep, 0.15 s at 27 mA per measurement and 1.5 s at 80 mA per report. The measurement shows that both local measurements and reports are cheaper, while the resting current is higher. With uncorrected raw integration the totals are instead 517 and 956 mAh per year respectively.

The old firmware ends up at about 50,000 mAh per year, assuming each cycle takes 2 s at 80 mA and 0.5 s at 27 mA.

Calculated battery life, without and with self-discharge of 3% per month:

| Usable capacity | 24 reports/day, without | 24 reports/day, with | 144 reports/day, without | 144 reports/day, with |
| ---: | ---: | ---: | ---: | ---: |
| 1,000 mAh | 925 days | 655 days | 425 days | 354 days |
| 1,200 mAh | 1,110 days | 747 days | 510 days | 412 days |
| 2,000 mAh | 1,850 days | 1,047 days | 850 days | 615 days |

3% per month is an assumption for LiPo, not a measurement. At 2%, 1000 mAh lasts 721 and 375 days respectively; at 5%, 558 and 321 days. At 24 reports per day, 1000 mAh therefore lasts more than a year across the whole range. At 144 reports per day it is just under a year at 3%, so about 1040 mAh is needed there. 1200 mAh lasts more than a year across the whole range. Unused capacity is not included.

Self-discharge is assumed to be proportional to the remaining charge:

```text
k                = −ln(1 − self-discharge per month) / 30.44
Battery life (d) = ln(1 + k × usable capacity (mAh) / mAh per day) / k
```

**The greatest uncertainty is the resting current and CurrentRanger's range switching.** The instrument repeatedly switched between the nA and µA ranges, and the mean includes transients from the switches. The startup spikes at wake-up are also uncertain. Verify the resting current and startup sequence with a known load or a fixed range, and collect more than two reports before using the battery life for sizing.

## Decisions and reasons

- **Deep sleep instead of light sleep.** The precompiled Arduino SDK has `CONFIG_PM_ENABLE` turned off, so the stack cannot stay on the network in automatic light sleep. That would require a custom SDK build.
- **The lowest TX power is 8 dBm, not 0.** Transmitting takes a few milliseconds per report. A lost frame can cost a second of receiving at 74 mA, which is considerably more expensive.
- **The stack's link quality limit is removed** (`MONITOR_ZIGBEE_MIN_JOIN_LQI` = 0, normally 32). Measured on 2026-12-28 on the lower floor: the coordinator was heard at about -93 dBm with an LQI around 10, and the device never tried to join. Without the limit it joined in 2.7 s and 7 of 8 reports were acknowledged. The margin is small, so a nearby router is still needed.
- **`rx_on_when_idle` is unchanged**, just as in Espressif's own deep sleep example. Turning it off may save more, but may also delay the acknowledgements and must be tested on hardware.
- **The platform is pinned to 3.3.7**, the version that was current when the code was last changed. Moving to 4.x requires rewriting the Zigbee code.

## Hardware

- Change the voltage divider from 220k/220k to 1M/1M and place 100 nF from `D0` to GND. This saves about 60 mAh per year, see [battery life with a 1M divider](#battery-life-with-a-1m-divider). The divider ratio is the same, so the code does not need to change.
- Check that the BME280 board has no power LED. One would draw more than everything else combined.
- Power the BME280 from 3V3, so that any regulator on the board does not draw current of its own.
- Make sure the signal is good, with a nearby router or an external antenna. Others have seen the XIAO ESP32-C6 take 10–20 s to reconnect.

### Battery life with a 1M divider

Calculated, not measured. The divider draws about 8.4 µA with 220k/220k and 1.9 µA with 1M/1M, based on an average of 3.7 V. The resting current with Zigbee then drops from 31.7 to about 25 µA. Self-discharge is 3% per month, as in the [table above](#measured-consumption).

| Usable capacity | 24 reports/day, 220k | 24 reports/day, 1M | 144 reports/day, 220k | 144 reports/day, 1M |
| ---: | ---: | ---: | ---: | ---: |
| 1,000 mAh | 655 days | about 735 days | 354 days | about 375 days |
| 1,200 mAh | 747 days | about 835 days | 412 days | about 435 days |
| 2,000 mAh | 1,047 days | about 1,150 days | 615 days | about 650 days |

With Thread the change makes almost no difference: 1000 mAh lasts about 162 days instead of 158 at 24 reports per day, and still 33 days at 144.

Compare the reported battery voltage with a multimeter after the change. Leakage current in the ADC input causes a larger error with 1M, around 50 mV at 50 nA. Adjust `MONITOR_BATTERY_DIVIDER_RATIO` if necessary.

## Remaining work

- [ ] Flash the debug build and check that the BME280 values are correct.
- [ ] Check in the log that the reports are acknowledged: `Report confirmed=0x7/0x7`. A lower first value means that a cluster has no binding, and the device then waits 1.5 s unnecessarily every time.
- [ ] Note the time on the same log line and how long the reconnection takes.
- [ ] Flash the battery build and check in Home Assistant that values arrive at least once an hour.
- [ ] Test the button: short press and 3 seconds.
- [ ] Turn off the coordinator for a while and check that the device finds its way back.
- [x] Measure Zigbee as described in the [Zigbee measurement](power-measurement-2027-01-01.md#zigbee) and update the table above.
- [ ] Decide on the battery capacity and adjust the intervals accordingly.

## Sources

- [ESP32-C6 datasheet](https://documentation.espressif.com/esp32-c6_datasheet_en.pdf): 802.15.4 draws 74 mA when receiving, 119 mA when transmitting at 0 dBm and 305 mA at 20 dBm. The CPU at 160 MHz draws 27 mA.
- [Seeed XIAO ESP32C6](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started): 15 µA in deep sleep for the whole board.
- [Slow reconnection after deep sleep](https://github.com/espressif/arduino-esp32/discussions/11328), discussion at arduino-esp32.


## Matter over Thread on battery

Build and pair `esp32c6_matter_thread_battery` as described in the [README](../README.md#thread-on-battery). The board enters deep sleep when it has no USB connection to a computer. `esp32c6_matter_thread` is still intended for continuous power.

The prebuilt Arduino core has `CONFIG_ENABLE_PERSIST_SUBSCRIPTIONS` enabled. Automatic light sleep and Matter ICD are turned off. To report, the board must therefore join Thread and Matter must resume a subscription after a restart. An empty report queue shows that the stack has finished its work. Also check that Home Assistant has actually received new readings.

With a negotiated maximum interval of one hour and `MONITOR_THREAD_REPORT_TIMEOUT_S=30`, the board tries to reconnect no later than 3,529 seconds after the last report, including time awake. The margin is 71 seconds: 35 for the reconnection and 1% of the interval for the RC oscillator that times the sleep. A shorter negotiated interval can cause more frequent wake-ups even when the values are stable.

The tested XIAO ESP32-C6 rejoined Thread after a restart. The Matter server resumed the session and Home Assistant recorded new values. The battery build stores the latest subscriber's IPv6 address and port to speed up discovery after wake-up. Matter still authenticates the controller. If Home Assistant restarts while the board is asleep, the device may be shown as unavailable until the next successful contact.

### Measured time per report

Measured on 2027-01-01 on USB, from restart until Home Assistant had acknowledged everything. The signal was around -50 dBm in an earlier measurement. For current and charge when powered through BAT, see the [measurement report with the Zigbee log](power-measurement-2027-01-01.md).

| Step | Time |
| --- | --- |
| Start and join Thread | about 1.5 s |
| The subscription is resumed | about 1 s |
| All attributes are resent, about 100 frames | about 3 s |
| Wait for the last acknowledgement before the board sleeps | 0.4 s (previously 1 s) |

About 6 s in total, compared with 0.60 s measured for Zigbee. The measurement through BAT gave 203 µAh for one Thread report, equivalent to about 1,780 mAh per year at 24 reports per day. The corresponding measured value for Zigbee is 10.8 µAh, about 95 mAh per year for the reports at 24 reports per day.

With 1000 mAh of usable capacity and 3% self-discharge per month, Thread lasts 158 days at 24 reports per day and 33 days at 144. Zigbee lasts 655 and 354 days respectively.

Home Assistant subscribes to all attributes, and Matter resends them every time the subscription is resumed. Sending only the readings is therefore the largest possible saving that remains. The Matter library also started Wi-Fi unnecessarily. It is now turned off, but that did not affect the time.

The board gives up after 15 s if no controller responds (`MONITOR_THREAD_CONTACT_TIMEOUT_S`) and after 30 s if a report gets stuck. A weak signal causes more retransmissions and longer times than in the table.

The battery build prints the time (`Report timing`) once after each start on USB.

### Hardware tests

- [x] Pair with a computer connected. Check that the serial monitor shows `EnvMon paired, Thread connected`.
- [ ] Pair on battery. Check that the board stays awake until Home Assistant shows readings and that the next report arrives.
- [x] Disconnect the computer. Measure the current during deep sleep, a local measurement and a full report with reconnection.
- [ ] Change the temperature by at least 0.3 °C. Check that the value in Home Assistant changes after two measurement cycles and that the next change also arrives.
- [ ] Check that the device is available after more than an hour with stable values. Home Assistant may show the same change time for unchanged values.
- [ ] Test a short press on D2 and recovery after the border router has been turned off.
- [x] Calculate the consumption with the measured charge per report. The Zigbee times above apply only to that build.
