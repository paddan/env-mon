# env-mon

ESP32-C6 Zigbee end-device firmware for EnvMon using a BME280 sensor.

## Project structure

- `src/` main firmware entrypoint (`Main.cpp`)
- `include/` shared project config headers (`BoardConfig.h`)
- `lib/bme280-sensor/` minimal forced-mode BME280 driver
- `lib/bme280-compensation/` Bosch compensation formulas (host-testable)
- `lib/report-policy/` decides when the radio is started (host-testable)
- `lib/tx-power-policy/` decides the Zigbee transmit power (host-testable)
- `lib/battery-sensor/` battery voltage sampling helper
- `lib/zigbee-env-monitor/` Zigbee endpoints, join flow, and reporting orchestration
- `zigbee.csv` partition layout tuned for Zigbee storage + coredump
- `hardware/coin-cell/` KiCad schematic, PCB layout and parts list for a CR2477-powered nRF54L15 board (Swedish notes). Not ordered or tested yet, and not supported by this firmware
- `enclosure/` 3D-printable box for the XIAO, BME280 and an EEMB LP603449 LiPo, designed in SolidCraft: `env-mon-box.sc` (parametric design). Export the base and the lid from SolidCraft and print them without supports. The lid snaps on and the BME280 is fastened with an M2 wood screw. The XIAO model inside the `.sc` file comes from [seeed-xiao-esp32c6-cad](https://github.com/saudadez21/seeed-xiao-esp32c6-cad) (CC BY-SA 4.0)
- `enclosure/*-er14505m.*` variant of the box for a non-rechargeable ER14505M (3.6 V, AA size) in a 1xAA holder with leads (Keystone 2461, 57 x 16.9 x 13.9 mm), 62.9 x 43.1 x 20.6 mm outside. For another holder, change `bat_l`, `bat_w`, `hold_h` and `hold_floor` in `env-mon-box-er14505m.sc`. **Take the battery out before connecting USB**: the XIAO charges whatever is on `BAT`, and this cell must not be charged

Builds in this repo are done with PlatformIO (`platformio.ini`). The platform version is pinned: Arduino core 4.x replaced the `esp_zb_*` API that the firmware uses. The pinned version needs PlatformIO running on Python 3.10-3.14. Homebrew's `platformio` runs on Python 3.15 and fails, so install PlatformIO with `uv`, which must be installed first:

```sh
brew install uv
uv tool install platformio --python 3.13
brew unlink platformio   # only if Homebrew's platformio is installed
uv tool update-shell     # puts ~/.local/bin on PATH; open a new terminal afterwards
```

`pio system info` shows which Python PlatformIO runs on.

## Build

```sh
pio run -e esp32c6_zigbee_ed         # battery build
pio run -e esp32c6_zigbee_ed_debug   # verbose logging, 30 s interval without USB, not for battery use
pio test -e native                   # host tests
```

## Upload

```sh
pio run -e esp32c6_zigbee_ed -t upload
```

## Monitor

```sh
pio device monitor -b 115200
```

## Features

- Zigbee temperature + humidity endpoint
- Zigbee pressure endpoint
- Zigbee RSSI endpoint
- Zigbee TX power endpoint
- Zigbee Diagnostics attributes for link metrics (`LastRSSI`, `LastLQI`)
- Zigbee custom cluster (`0xFC00`) with TX power attribute (`0x0000`, dBm)
- Same Zigbee model (`EnvMon`) on every device; units are told apart by IEEE address, which the debug build logs at startup
- Local serial measurement logging even when Zigbee is not connected
- Configurable measurement interval on battery (`MONITOR_MEASURE_INTERVAL_S`) and while connected to a computer over USB (`MONITOR_USB_MEASURE_INTERVAL_S`)
- Deep sleep between measurements; the radio is only started when a value has changed or a heartbeat is due
- Short rejoin timeout and a doubling retry interval while the network is unreachable
- Factory reset of Zigbee NVRAM by holding reset button for ~3 seconds

## Wiring (XIAO ESP32-C6)

Pins are named as printed on the XIAO board.

| XIAO marking | GPIO | Connect to | Build flag |
| --- | --- | --- | --- |
| `D10` | GPIO18 | BME280 `SDA` | `MONITOR_BME280_SDA_PIN=D10` |
| `D9` | GPIO20 | BME280 `SCL` | `MONITOR_BME280_SCL_PIN=D9` |
| `3V3` | - | BME280 `VCC` / `VIN` | - |
| `GND` | - | BME280 `GND`, button, divider bottom | - |
| `D0` (also `A0`) | GPIO0 | Battery divider midpoint | `MONITOR_BATTERY_PIN=A0` |
| `D2` | GPIO2 | Button, other side to `GND` | `MONITOR_RESET_PIN=GPIO_NUM_2` |
| `BAT+` / `BAT-` pads (underside) | - | Battery | - |

- Keep every wire away from the ceramic antenna at the end opposite the USB connector. `D9` and `D10` are next to `3V3` and `GND`, on the side facing the BME280 in the enclosure, so no sensor wire has to cross the board.
- Battery divider: `BAT+` -> 220k -> `D0` -> 220k -> `GND` (ratio 2:1, `MONITOR_BATTERY_DIVIDER_RATIO=2.0f`). 1M/1M with 100 nF from `D0` to `GND` draws less; see [Hardware](#hardware).
  Without the divider, battery reads stay near 0 V.
- The button is active-low with the internal pull-up, so no external resistor is needed.
  It must stay on `D0`-`D2` (GPIO0-GPIO2): only LP GPIOs can wake the chip from deep sleep, and `D3`-`D10` are not LP GPIOs on the XIAO.

Other defaults: `MONITOR_MEASURE_INTERVAL_S=300`, `MONITOR_USB_MEASURE_INTERVAL_S=10`, `MONITOR_ZIGBEE_REJOIN_TIMEOUT_MS=8000`. Adjust pins in `platformio.ini` build flags as needed.

## Without Zigbee network

If no Zigbee coordinator/network is available yet, firmware will still boot, take a measurement, and print it to serial logs.
After a failed pairing (2 minutes) it sleeps for `MONITOR_UNPAIRED_SLEEP_S` (24 h). Press the reset button to try again immediately.

## Zigbee behavior

This firmware acts as a Zigbee end device. It measures locally, updates Zigbee attributes, and then either stays awake or sleeps depending on how it is powered and connected.

### Startup and join flow

1. The device boots and reads BME280 + battery values.
2. Zigbee starts in end-device mode.
3. If the node is not already joined, it starts network steering and waits for a coordinator.
4. After a successful pairing, ZHA interviews the device and discovers its endpoints. The first report is sent after the interview.
5. During battery-powered operation, the node sleeps between measurements.

When a computer is connected over USB, deep sleep is skipped so the device stays awake for development, pairing, and debugging.

### Endpoints exposed to Home Assistant

- endpoint `10`: temperature, humidity, battery, diagnostics attributes
- endpoint `11`: pressure
- endpoint `12`: RSSI as an Analog Input sensor
- endpoint `13`: TX power as an Analog Input sensor

ZHA should normally create entities for temperature, humidity, pressure, battery, and may also expose RSSI / TX power after a fresh interview.
If endpoint `12` or `13` was added after the device was already paired, re-pair the node so ZHA interviews the new endpoint layout.
If the device is factory new and pairing to ZHA, it uses maximum Zigbee TX power. For an already joined device the learned TX power is reused. It starts at maximum, is increased one step when the coordinator does not confirm a report, and reduced one step after ten confirmed reports in a row. When the signal is weaker than `MONITOR_ZIGBEE_TX_POWER_WEAK_RSSI_DBM` (-75 dBm) or the network could not be reached, maximum power is used.

The Zigbee stack normally refuses a parent with a link quality below 32. `MONITOR_ZIGBEE_MIN_JOIN_LQI` (0) removes that limit, because the node can still get its reports through at around -90 dBm. There is little margin at that level, so a mains-powered Zigbee router nearby is still the better solution.

## Home Assistant

This device is intended to join a Home Assistant Zigbee network as a Zigbee end device.

### Pairing with ZHA

1. In Home Assistant, go to `Settings -> Devices & Services -> Zigbee Home Automation`.
2. Click `Add Device` and put ZHA into permit-join mode.
3. Power up the device, or reboot it after flashing.
4. Wait for the device to join.

It should appear with:

- manufacturer: `JPL Design`
- model: `EnvMon`

All units show the same model, so rename each device in Home Assistant. The IEEE address is printed on the `Zigbee identity` line in the debug build's serial log.

### Expected entities

With ZHA, the standard clusters should normally expose:

- temperature
- humidity
- pressure
- battery level
- RSSI
- TX power

Pressure may be shown with a different unit name depending on integration handling, but the firmware publishes pressure from the Zigbee pressure measurement cluster.
RSSI and TX power are exposed on separate Analog Input endpoints and may require a fresh join/interview before they appear.

### Custom diagnostics attributes

The firmware also exposes extra link metrics on endpoint `10`:

- Diagnostics cluster `0x0B05`
  - `LastLQI` `0x011C`
  - `LastRSSI` `0x011D`
- Custom cluster `0xFC00`
  - `TX power dBm` `0x0000`

These extra attributes are useful for diagnostics, but Home Assistant does not always create entities for them automatically.
In ZHA you can inspect them from the device page via cluster management / attribute reads if needed.

### Re-pairing / factory reset

If the device does not join as expected, clear its Zigbee state and pair again:

- start permit-join in Home Assistant
- hold the reset button for about 3 seconds; the device wakes up, forgets its network and starts pairing

A short press wakes the device and sends a report immediately.

The reset input is active-low by default on `D2` (`GPIO_NUM_2`), so a button press should pull the pin to `GND`.

### ZHA troubleshooting

If the device joins the Zigbee network but does not show up as a usable Home Assistant device, check these points:

- make sure you are not looking at the coordinator device page; the coordinator is typically `CC2652` / `Texas Instruments` and has `Nwk: 0x0000`
- the EnvMon device should appear separately with manufacturer `JPL Design`, model `EnvMon`, and the IEEE address from the serial log (for example `58:e6:c5:ff:fe:19:ae:20`)
- if needed, enable temporary debug logging in Home Assistant using the `logger.set_level` action for:
  - `zha: debug`
  - `zigpy: debug`
  - `zigpy_znp: debug`
- during pairing, look for log lines similar to:
  - `New device ... joined the network`
  - `Requesting 'Node Descriptor'`
  - `Discovered endpoints`
  - `SimpleDescRsp`
- if pairing still fails, remove any stale EnvMon device entry in ZHA, start `Add device` again, then trigger a Zigbee factory reset on the node and retry

When a computer is connected over USB, the firmware stays awake and skips deep sleep to make ZHA interview/debugging easier.

### Sleep behavior

- USB connected to a computer: the node stays awake, keeps the serial monitor alive, and measures and publishes every `MONITOR_USB_MEASURE_INTERVAL_S` (10 s). The serial port does not have to be open
- chargers and power banks are not detected, because the board has no pin that senses USB power; the node then behaves as on battery
- when the USB cable is removed, the node goes to sleep after about 10 seconds
- USB is detected when the radio has been used: at power-on, after a button press, or at the next report (at most `MONITOR_REPORT_HEARTBEAT_S`, 1 h). Press the button after plugging in to switch right away
- battery / standalone mode: the node measures every `MONITOR_MEASURE_INTERVAL_S` with the radio off and only starts Zigbee when a report is due
- after pairing, the node can stay awake for `MONITOR_FIRST_JOIN_AWAKE_S` seconds to give ZHA time to finish its initial interview
- already-paired battery boots use `MONITOR_ZIGBEE_REJOIN_TIMEOUT_MS` before giving up, and the retry interval doubles up to `MONITOR_RETRY_MAX_INTERVAL_S`

## Battery power notes

Background, design decisions and remaining hardware checks are in [docs/low-power.md](docs/low-power.md) (Swedish).

A report is sent when at least one of these is true:

| Condition | Setting | Default |
| --- | --- | --- |
| Temperature changed | `MONITOR_REPORT_TEMP_DELTA_C` | 0.3 °C |
| Humidity changed | `MONITOR_REPORT_HUMIDITY_DELTA_PCT` | 2 % |
| Pressure changed | `MONITOR_REPORT_PRESSURE_DELTA_HPA` | 1 hPa |
| Heartbeat | `MONITOR_REPORT_HEARTBEAT_S` | 1 h |

Changes are sent at most every `MONITOR_REPORT_MIN_INTERVAL_S` (10 min). Battery, RSSI and TX power follow along every `MONITOR_DIAGNOSTICS_INTERVAL_S` (6 h).

### Estimated consumption

Calculated from the ESP32-C6 datasheet (74 mA receive, 27 mA CPU) and Seeed's 15 µA deep sleep figure, **not measured**. Assumes 0.15 s per measurement and 1.5 s at 80 mA per report.

| Item | mAh per year |
| --- | --- |
| Deep sleep, 15 µA | 131 |
| 220k/220k battery divider, 9 µA | 77 |
| 288 measurements per day | 118 |
| 24 reports per day (stable values) | 292 |
| 144 reports per day (worst case) | 1752 |

That is about 620 mAh per year with stable values and 2100 mAh in the worst case. Allow for self-discharge and unusable capacity as well. The time per report depends on how fast the node rejoins, so measure it with a power profiler before trusting the numbers.

### Hardware

- Replace the 220k/220k battery divider with 1M/1M and add 100 nF from `D0` to GND: 2 µA instead of 9 µA.
- Use a BME280 board without a power LED. The LED alone draws more than everything else combined.
- Power the BME280 from 3V3. The regulator on 5 V breakout boards adds its own quiescent current.
- A weak signal makes rejoining slow, which is what costs the most. Place a router nearby or use an external antenna.

## Link metrics reporting

Each diagnostics report publishes:

- `RSSI` from filtered IEEE 802.15.4 frame metadata
- `LQI` derived from the filtered RSSI value
- Zigbee transmit power (`TX power`, dBm) read from the Zigbee stack

`RSSI` and `LQI` are no longer taken from `esp_ieee802154_get_recent_*()`. The firmware now captures 802.15.4 frame info from:

- inbound unicast frames addressed to this device
- ACK frame metadata for outbound acknowledged unicast transmissions

This avoids reporting arbitrary “most recent frame” values from unrelated or stale traffic. If no fresh matching frame metadata has been seen recently, RSSI/LQI are reported as unavailable instead of publishing stale values. The serial log still shows the raw hardware `LQI` value for debugging, but the Zigbee `LastLQI` attribute is derived from filtered RSSI because the raw `LQI` on ESP32-C6 is not stable enough to expose directly.

Zigbee mapping on endpoint `10`:

- Diagnostics cluster (`0x0B05`)
  - `LastLQI` (`0x011C`)
  - `LastRSSI` (`0x011D`)
- Custom cluster (`0xFC00`)
  - `TX power dBm` (`0x0000`, signed 8-bit)

Additional ZHA-friendly sensor endpoints:

- endpoint `12`
  - Analog Input cluster
  - RSSI in dBm
- endpoint `13`
  - Analog Input cluster
  - TX power in dBm
