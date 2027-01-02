# Power measurement of EnvMon with Matter over Thread and Zigbee

**1 January 2027 · XIAO ESP32-C6 · battery builds on external power**

The logs showed an average of **about 32 µA at rest** for both protocols. A local measurement took 82 ms with Matter over Thread and 38 ms with Zigbee. When the board reported to Home Assistant, Thread was awake for 6.4 s and used about 203 µAh. The corresponding Zigbee report took 0.60 s and used about 10.8 µAh. At one report per hour, wake-ups with a report account for roughly **84% of the daily consumption for Thread**, compared with **24% for Zigbee**.

The Thread measurement captured one wake-up of each type in just over ten minutes. The Zigbee measurement ran for 20 minutes and captured two local measurements and two reports. That is enough for a first comparison and battery estimate, but not to determine the spread. CurrentRanger's automatic range switching caused transients in both logs, so the resting current is preliminary.

## Results and comparison

| Quantity | Matter over Thread | Zigbee |
| --- | ---: | ---: |
| Mean current at rest | 32.5 µA² | 31.7 µA² |
| Time for a local measurement | 82 ms | 38 ms |
| Charge per local measurement | approx. 0.6 µAh | approx. 0.23 µAh¹ |
| Time for a measurement with a report | 6.41 s | 0.60 s |
| Charge per measurement with a report | 203 µAh | 10.8 µAh¹ |
| Calculated consumption at 24 reports/day | 5.83 mAh/day | 1.08 mAh/day |
| Calculated consumption at 144 reports/day | 30.16 mAh/day | 2.35 mAh/day |

¹ Corrected for CurrentRanger's startup spike at the range switch. Uncorrected raw integration gives 1.44 µAh for a local measurement and 11.46 µAh for a report; see the sections on Zigbee and sources of error.

² Mean of the instrument's log. Transients when CurrentRanger switches between the nA and µA ranges are included; the value is therefore preliminary and not a calibrated measurement of a stable resting current.

## Matter over Thread

### Timeline, Swedish standard time (CET)

- **19:21:31** Logging started. The board was already running and paired. Cold start and pairing are therefore not included.
- **19:25:56** The board woke up and returned to rest after about 82 ms. No new Matter session was seen on the server. We interpret this as a local measurement.
- **19:30:55.85** The board woke up after another five minutes. The temperature had changed from 23.38 to 29.79 °C. The Matter server resumed the session at 19:30:59. Home Assistant recorded the temperature and 3.778 V at 19:31:01.
- **19:31:02.26** The current dropped back to the resting level. Logging continued until 19:32:01.

## Zigbee

- **21:11:40** Logging started on battery with the XIAO's USB cable unplugged. The board was already paired with ZHA as IEEE `58:e6:c5:ff:fe:11:02:a4`. Cold start and pairing are therefore not included.
- **21:13:36.050** The board woke up and sent a report. Home Assistant recorded 18.39 °C and 42.03% at 21:13:36. The current returned to rest after 0.572 s.
- **21:18:35.063** The board made a local measurement in 0.036 s. No new values reached Home Assistant.
- **21:23:34.917** The next report was sent. Home Assistant recorded 21.82 °C and 34.54% at 21:23:35. Active time was 0.625 s.
- **21:28:33.812** A local measurement was made in 0.040 s, with no new values in Home Assistant.
- **21:31:40** Logging ended. The next report arrived at 21:33:35 with 22.24 °C and 33.50%, outside the logged period.

The two reports produced new values in Home Assistant, while the two local measurements did not. This pattern matches the firmware's five-minute interval and ten-minute minimum spacing between reports.

## Calculated battery life

The model assumes 288 measurements per day, one every five minutes. A report replaces a local measurement because the report sequence already includes reading the BME280. Each successful report is assumed to cost as much as the ones we captured.

### Matter over Thread

| Usable capacity | One report per hour | One report every ten minutes |
| ---: | ---: | ---: |
| 1,000 mAh | 171 days | 33 days |
| 1,200 mAh | 206 days | 40 days |
| 2,000 mAh | 343 days | 66 days |

For R reports and L = 288 − R local measurements per day:

```text
Rest (h)         = 24 − (6.406 × R + 0.0823 × L) / 3600
mAh per day      = 0.03254 × rest (h) + 0.000644 × L + 0.20343 × R
Battery life (d) = usable capacity (mAh) / mAh per day
```

At 24 reports this is roughly 0.78 mAh at rest, 0.17 mAh for local measurements and 4.88 mAh for wake-ups with a report per day. That is equivalent to a total of about 2,130 mAh per year.

### Zigbee

| Usable capacity | One report per hour | One report every ten minutes |
| ---: | ---: | ---: |
| 1,000 mAh | 925 days | 425 days |
| 1,200 mAh | 1,110 days | 510 days |
| 2,000 mAh | 1,850 days | 850 days |

For Zigbee, the same method gives:

```text
Rest (h)         = 24 − (0.5986 × R + 0.0381 × L) / 3600
mAh per day      = 0.03172 × rest (h) + 0.000228 × L + 0.010815 × R
Battery life (d) = usable capacity (mAh) / mAh per day
```

At 24 reports this is roughly 0.76 mAh at rest, 0.06 mAh for local measurements and 0.26 mAh for wake-ups with a report per day. That is equivalent to about 395 mAh per year. At 144 reports it is about 860 mAh per year. With uncorrected raw integration the corresponding figures are 1.42 and 2.62 mAh per day.

Actual battery life is affected by factors such as the subscription interval, radio link, retries, battery voltage and self-discharge. No battery was discharged during the test.

## Setup and sources of error

- **Firmware** — Git `edc5f24`. Matter over Thread ran in the PlatformIO environment `esp32c6_matter_thread_battery`, the regular build after debugging. Zigbee ran in `esp32c6_zigbee_ed`, the battery build, with the same BME280 and voltage divider. The Zigbee device was paired with ZHA and showed temperature, humidity, pressure, battery, RSSI, TX power, identify and LQI. The local tests passed 46 of 46.
- **Power supply** — Velleman set to 4.2 V with a 1 A current limit. CurrentRanger in series on the positive side and 470 µF in parallel across BAT at the board. The XIAO's USB was unplugged in both measurements. The measurement covers the entire load after the instrument. The resistor values were not verified. The voltage at BAT under the Zigbee load was not measured separately.
- **Thread instrument** — LowPowerLab CurrentRanger R3 with firmware 1.1.6, automatic range switching and USB logging. 846,392 values over 630.25 s, about 1,343 values/s. The timestamps were interpolated within each received USB block.
- **Zigbee instrument** — CurrentRanger R3 with firmware 1.1.7, AutoRanging on, AutoOff `SMART`, exponent format and USB logging. 1,320,941 values over 1,200.137 s, about 1,101 values/s, in 1,267,799 received USB blocks and with no corrupt lines. The last values ZHA showed before the measurement were RSSI −77 dBm and TX power 20 dBm.
- **Power supply problems** — In earlier Thread attempts at 4.0 V, the ESP32 recorded a restart caused by undervoltage. The current was then often around 50–70 mA without a successful report. These attempts are not included in the results. Long leads and several connectors may have contributed. The board's reported 3.778 V is an ADC value during operation. The voltage drop across the leads was not measured at the same time.
- **Aborted Zigbee attempts** — An earlier log contained a cold start, pairing and two local measurements and was cut short after 680.5 s when AutoOff turned off the instrument. A second log was stopped after 732 s because CurrentRanger had got stuck in the mA range with a negative baseline. Neither is used in the results.
- **Measurement uncertainty, Thread** — The OLED screen showed white blocks and the instrument often switched between nA and µA. USB logging continued. The 16 full seconds with only the µA range gave a mean of 36.7 µA. These seconds are a selected sample. Treat the resting current as preliminary. Individual spikes at range switches are uncertain. Without the first peak value, the local measurement changes from 0.64 to 0.55 µAh and the report from 203.43 to 203.33 µAh.
- **Measurement uncertainty, Zigbee** — The log has 6,630 gaps longer than 20 ms. They average 42 ms, total 279 s, and recur about 181 ms apart, which coincides with the 180 ms OLED update interval in firmware 1.1.7. The timestamps were interpolated within received USB blocks. The trapezoidal integration bridges the gaps but may miss short current spikes.
- **Range switches at rest** — In both logs CurrentRanger repeatedly switched between the nA and µA ranges. In the Zigbee log the nA range showed a slow ramp towards about 3 µA, while each µA period started around 2,100 µA and decayed. These transients are instrument behaviour and are included in the mean in the same way as for Thread. This explains why the resting current is uncertain and must be verified with a known load or a fixed range.
- **Startup spikes at wake-up** — The Zigbee events begin with 0.55–1.39 A for 0.7–5.5 ms, probably a result of the range switch to mA. Raw integration gives 1.44 µAh for a local measurement and 11.46 µAh for a report. If the integration instead starts at the first value below 100 mA, the results are 0.23 and 10.8 µAh respectively. The difference is greatest for the short local measurements. Thread's spikes are also uncertain, as noted above.

## Measurement data and analysis method

[Per-second means for Thread](measurements/2027-01-01-thread-seconds.csv) and [raw data around Thread's two wake-ups](measurements/2027-01-01-thread-events.csv) are included in the project. For Zigbee there are [per-second means](measurements/2027-01-01-zigbee-seconds.csv) and [raw data around the four wake-ups](measurements/2027-01-01-zigbee-events.csv). The complete raw logs are stored locally in `build/measurements/thread42-1798827691.csv` and `build/measurements/zigbee-1798834299.csv`, outside version control. Time in the Thread files is counted from 19:21:31.557 CET and in the Zigbee files from 21:11:40.107 CET.

1. Group current values above 5 mA into one event if they are no more than 0.6 s apart. Active time is the time between the first and last value above the threshold.
2. Integrate the current with the trapezoidal rule from 20 ms before to 250 ms after the event. Use raw data in amperes and seconds. Multiply the result in ampere-seconds by 1,000,000 / 3,600 to get µAh. Integrate the excerpts separately. For Zigbee, the corrected integration instead starts at the first value below 100 mA, because the startup spikes otherwise dominate. Thread is presented as before, without that correction.
3. Calculate the resting current as the mean of the per-second means. Exclude seconds that overlap an event or are within 0.5 s of one. For Thread, more than 1,200 samples per second were required, leaving 619 seconds. For Zigbee, more than 1,000 samples were required because the log has fewer samples per second, leaving 1,191 seconds. The median of the per-second means in the Zigbee log was 38.0 µA.

## Further testing

1. Calibrate CurrentRanger with a known load in both the µA and mA ranges. Try locking the µA range for the resting current so that the transients from nA/µA switching can be separated from the load.
2. Collect at least ten local measurements and ten confirmed reports per protocol. Vary the temperature between the reports and check reception in Home Assistant.
3. Present spread, failed attempts and retransmissions separately. Measure the voltage at BAT under load and compare the battery's actual discharge with the model.
