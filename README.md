# env-mon

EnvMon reads a BME280 on a Seeed XIAO ESP32-C6. Choose one protocol when you flash the board. All builds use the same wiring.

| PlatformIO environment | Home Assistant integration | Power |
| --- | --- | --- |
| `esp32c6_zigbee_ed` (default) | [ZHA](#pairing-with-zha) | Battery with deep sleep, or USB |
| `esp32c6_matter_thread_battery` | [Matter over Thread](#thread-on-battery) | Experimental deep sleep, awake on USB |
| `esp32c6_matter_thread` | [Matter over Thread](#matter-over-thread-in-home-assistant) | Continuous power, stays awake |
| `esp32c6_zigbee_ed_debug` | ZHA with verbose logging | USB for development |

**Remove any non-rechargeable ER14505M cell before connecting USB.** The [XIAO charging circuit](https://wiki.seeedstudio.com/xiao_esp32c6_getting_started/) is intended for rechargeable cells.

## Project structure

- `src/Main.cpp` Zigbee firmware
- `src/MatterThread.cpp` Matter over Thread firmware
- `src/ThreadSleep.cpp` battery-only Thread sleep and subscription handling
- `include/` shared project config headers and climate sampling (`BoardConfig.h`, `Climate.h`)
- `lib/bme280-sensor/` minimal forced-mode BME280 driver
- `lib/bme280-compensation/` Bosch compensation formulas (host-testable)
- `lib/report-policy/` shared measurements, reporting and sleep policy (host-testable)
- `lib/tx-power-policy/` decides the Zigbee transmit power (host-testable)
- `lib/battery-sensor/` battery voltage sampling helper
- `lib/zigbee-env-monitor/` Zigbee endpoints, join flow, and reporting orchestration
- `envmon_zigbee.csv` and `matter_thread.csv` partition layouts for the 4 MB XIAO
- `enclosure/` 3D-printable box for the XIAO, BME280 and an EEMB LP603449 LiPo, designed in SolidCraft: `env-mon-box.sc` (parametric design). Print `env-mon-box-base.step` and `env-mon-box-lid.step` without supports. The lid is stored in its assembled position, so turn it upside down in the slicer. Export both files again after changing the design. The lid snaps on and the BME280 is fastened with an M2 wood screw. The XIAO model inside the `.sc` file comes from [seeed-xiao-esp32c6-cad](https://github.com/saudadez21/seeed-xiao-esp32c6-cad) (CC BY-SA 4.0)
- `enclosure/*-er14505m*` variant of the box for a non-rechargeable ER14505M (3.6 V, AA size) in a 1xAA holder with leads (Keystone 2461, 57 x 16.9 x 13.9 mm), 62.9 x 43.1 x 20.6 mm outside. For another holder, change `bat_l`, `bat_w`, `hold_h` and `hold_floor` in `env-mon-box-er14505m.sc`. **Take the battery out before connecting USB**: the XIAO charges whatever is on `BAT`, and this cell must not be charged

The CR2477-powered nRF54L15 board has its own repo, [env-mon-coin](https://github.com/paddan/env-mon-coin).

Builds in this repo are done with PlatformIO (`platformio.ini`). Zigbee uses Arduino 3.3.7 for the `esp_zb_*` API. Matter uses Arduino 4.0.0 for [Thread selection on the root endpoint](https://docs.espressif.com/projects/arduino-esp32/en/latest/libraries/matter/matter.html). Switching builds can take a few minutes while PlatformIO switches SDK packages. Use PlatformIO with Python 3.10-3.14. Homebrew's `platformio` runs on Python 3.15 and fails, so install PlatformIO with `uv`, which must be installed first:

```sh
brew install uv
uv tool install platformio --python 3.13
brew unlink platformio   # only if Homebrew's platformio is installed
uv tool update-shell     # puts ~/.local/bin on PATH; open a new terminal afterwards
```

`pio system info` shows which Python PlatformIO runs on.

## Build

```sh
pio run -e esp32c6_matter_thread_battery  # experimental Thread deep sleep
pio run -e esp32c6_matter_thread          # always-on Thread
pio run -e esp32c6_zigbee_ed         # battery build
pio run -e esp32c6_zigbee_ed_debug   # verbose logging, 30 s interval without USB, not for battery use
pio test -e native                   # host tests
```

## Upload

Choose the environment in PlatformIO Project Tasks and select **Upload**, or run one of these commands.

```sh
pio run -e esp32c6_matter_thread_battery -t upload
pio run -e esp32c6_matter_thread -t upload
pio run -e esp32c6_zigbee_ed -t upload
```

A normal USB upload writes the matching partition table and firmware. Both Thread builds share one credential store. Zigbee uses a separate flash region. Avoid a full flash erase or writing a combined factory image when switching back. Each protocol needs its own initial pairing. Home Assistant sees two separate devices, so check which entities your automations reference.

## Monitor

```sh
pio device monitor -b 115200
```

Close the monitor before uploading or printing a label, because only one program can use the port.

## Matter over Thread in Home Assistant

1. Set up the [Matter integration](https://www.home-assistant.io/integrations/matter/) and a [Thread border router](https://www.home-assistant.io/integrations/thread/). Sync the intended Thread network credentials to the phone running the Home Assistant Companion app. Enable Bluetooth and stay near EnvMon.
2. After uploading either Thread build, print the [device label](#print-a-matter-label) once. A valid BME280 reading is required before Matter starts. On battery, press RESET once to wake an unpaired board and start pairing within three minutes.
3. Turn Wi-Fi off and on again on the phone right before pairing, and keep the screen on until it is done. This avoids a [known IPv6 problem](#pairing-stops-after-bluetooth).
4. On [iPhone](https://www.home-assistant.io/integrations/matter/), open **Settings → Connectivity → Matter → Add device** and select **No, it's new**. Scan the printed QR code or use **More options** to enter the manual code. Confirm the uncertified accessory warning only for a board you trust. Choose a unique name and room in Home Assistant.
5. Verify temperature, relative humidity and pressure in Home Assistant. The Power Source endpoint provides voltage and a linear LiPo charge estimate with a battery divider. The estimate assumes 3.0–4.2 V. The Zigbee RSSI and TX power entities are specific to ZHA.

This development build uses a test attestation certificate. The local Matter.js server accepts development certificates permanently (`ENABLE_TEST_NET_DCL=true`) and keeps Matter OTA enabled. These settings apply to the entire server, including possible test updates. No server changes are needed for additional boards. Keep pairing codes and Thread credentials out of this repository.

Press and release the built-in **RESET** button once for a normal reboot. To clear an old pairing, press and release **RESET three times**, pressing again as soon as the onboard LED flashes after each of the first two presses. Each flash means the count has been saved. Pressing again before the flash can interrupt startup too soon. After restart the onboard LED flashes once per second while the commissioning window is open or pairing is in progress. Scan the existing label. The flashes stop after commissioning, timeout or sleep. If an unpaired board times out, press RESET once to try again. This removes all Matter fabrics and Thread credentials on the device. Remove the old entry in Home Assistant before pairing again. That alone can leave credentials on the device, so press RESET three times as well.

The XIAO can report RESET and applying power identically. Rapid power cycling can therefore trigger the same sequence. The first two starts each leave a counter in NVS for 2.5 seconds before normal startup. Removing power during that window can leave an unfinished count until the next start. Let the board run for at least five seconds after installing a battery before starting a new sequence. Timer wakeups skip the counter and delay.

If fitted, a short press on D2 takes another sample. Hold D2 for 3 seconds to reset Matter and start over. The always-on Thread build updates the local sensor attributes every 10 seconds with a USB host and every 300 seconds otherwise. Matter subscriptions determine when the controller receives changes.

### Pairing stops after Bluetooth

If the phone waits for several minutes and then fails, the rest of the network may be unable to reach the phone over IPv6. **Turn Wi-Fi off and on again on the phone**, stay on the same network, press RESET once on EnvMon and pair again right away.

Bluetooth only covers the first part of the pairing. The phone then contacts EnvMon through the border router, and the replies come back over IPv6. To deliver them, the border router must find the phone with an IPv6 multicast (neighbor discovery). If that multicast never reaches the phone, the replies are lost even though IPv4 and everything else on the phone works.

This happened on 2026-12-30 with an iPhone on UniFi Wi-Fi. The phone answered every IPv4 ping but no IPv6 ping until its Wi-Fi was restarted. Pairing then took about 40 seconds.

To check the phone, find its IPv6 address under **Settings → Wi-Fi → (i)** and ping it from a Mac on the same network. No reply over IPv6 while IPv4 works points to this problem.

```sh
ping -c 10 <phone IPv4 address>
ping6 -c 10 <phone IPv6 address>
```

On USB, the serial monitor shows `Msg Retransmission ... failure` and `CASESession timed out while waiting for a response` after EnvMon has joined Thread.

The likely cause is the UniFi setting **Multicast to Unicast**. Turn it off for the phone's Wi-Fi network. The phone was on 5 GHz with the screen on, and 90 packets of each type were sent:

| Packets that reached the phone | Setting on | Setting off | Off, 14 minutes later |
|---|---|---|---|
| IPv6 multicast to the phone | 13 | 79 | 79 |
| IPv4 broadcast | 11 | 76 | 78 |

- The test has not been repeated with the setting turned back on, but pairing worked at the first attempt on 2027-01-01 with the setting off. The phone probably reconnected to Wi-Fi when the setting changed. An earlier Wi-Fi restart on its own did not stop the losses.
- With normal phone use between the tests, as little as 35 % arrived. [Power saving on Wi-Fi](https://www.rfc-editor.org/rfc/rfc9119#section-3.1.4) is a likely reason, so keep the screen on while pairing.
- IGMP Snooping was off and Proxy ARP was on in all three tests. Snooping does not explain the losses, because it never filters broadcast.
- The [DTIM period](https://help.ui.com/hc/en-us/articles/32065480092951) was left at the UniFi default, which is 3 on 5 GHz.

Pairing can work despite the losses, so try again if it fails.

### Values stop arriving over Thread

On battery, EnvMon can stay silent for almost an hour when the readings are stable. If nothing arrives for longer than that, check whether the Thread network has split. Border routers that share a network name but have lost contact with each other form separate partitions, and a device can end up behind a router that Home Assistant cannot reach.

List the border routers from a Mac, and then look up each one:

```sh
dns-sd -B _meshcop._udp local
dns-sd -L "<border router name>" _meshcop._udp local
```

Compare the `nn` (network name), `xp` (extended PAN ID) and `pt` (partition ID) values. If `nn` and `xp` match but `pt` differs, the network has split.

This happened on 2026-12-30 with a Nanoleaf Shapes panel and an OpenThread border router. The panel did not answer direct IPv6 packets, while the other router and a device behind it did. After the panel was unplugged and RESET was pressed once on EnvMon, the board joined through the other router and values arrived again without a new pairing. The restart may have helped too. Others have [reported the same problem](https://community.home-assistant.io/t/nano-leaf-border-router-death/781063) with Shapes panels.

To fix it:

1. Unplug the border router that does not work and wait two minutes.
2. Press RESET **once** on EnvMon. Three presses clear the pairing.
3. If no values arrive, the board may be out of range of the remaining router. Move the router closer or add a mains-powered Thread device in between.

A Nanoleaf Shapes panel rejoins the same Thread network when it gets power again, and the Nanoleaf app had no setting to turn Thread off. To use the panel without Thread:

1. Remove it from the Nanoleaf app and Apple Home.
2. With the panel powered on, hold **Power** and **+** for 10 seconds until the controller LEDs flash quickly.
3. Do not add it to the Nanoleaf app or Apple Home again, because it may get the Thread credentials back. Use the [Nanoleaf integration](https://www.home-assistant.io/integrations/nanoleaf/) in Home Assistant instead.
4. Run `dns-sd -B _meshcop._udp local` again and check that the panel is no longer listed.

This worked on 2026-12-30, and the panel kept its Wi-Fi connection. It has not been tested for longer. Another user reports that a reset panel became a border router again after some days, so check again if values stop. Moving the panel to a guest network may not help, because it can still reach EnvMon by radio.

### Print a Matter label

Both Thread environments automatically create `labels/EnvMon-<serial>.pdf` after a successful USB **Upload** in PlatformIO or `pio run -t upload` with the selected Thread environment. Keep the board connected until the path appears. The first run uses `uv` to install the PDF dependencies. If multiple boards are connected, specify `--upload-port`. An unchanged PDF is left in place. Builds and Zigbee uploads skip this step.

If the firmware uploaded but the PDF failed, check the BME280 and close the serial monitor. To retry or reprint without flashing, find the port with `pio device list` and run the following command with that port.

```sh
uv run --python 3.13 tools/label.py /dev/cu.usbmodem103401
```

Print the A4 PDF in `labels/` at 100% and cut along the marks (36 × 20 mm). The tool requests the code directly over USB, including on an already paired board. No setup payload is sent to a website. Keep the label private, preferably inside the enclosure. The PDF contains a pairing credential and is excluded from Git. An unpaired board also shows the QR and manual code in a dark UTF-8 serial terminal at 115200 baud.

The board generates a random setup PIN once and stores it in a separate NVS partition at 0x3BD000. Both Thread variants keep it through normal uploads, power cycles and a Matter reset via RESET or D2. A full flash erase or overwriting this partition requires a new label. Avoid older partition layouts and cloning flash. Share an already paired device through Home Assistant if you want to add another controller.

### Thread on battery

The `esp32c6_matter_thread_battery` build is experimental. You can pair it on battery using the printed label. After pairing it stays awake for up to three minutes until the new controller has subscribed. A computer keeps it awake, so unplug the data cable to test battery operation. A USB charger or power bank also allows sleep. D2 wakes the board immediately.

- On battery, EnvMon measures every 5 minutes. With stable readings it goes straight back to deep sleep. Changes use the [same thresholds as Zigbee](#zigbee-battery-power-notes), with a 10-minute minimum between change reports.
- When a report is due, the board starts Thread as an end device. Matter attempts to resume saved subscriptions. The board waits for active subscriptions and a quiet reporting queue before sleeping. Controllers that have never subscribed are ignored. A controller that misses three reports in a row while another one gets them is only waited for at every eighth report. The board gives up after 15 seconds if no controller answers, and after 30 seconds if the reports stall. Failed attempts back off from 5 minutes to 1 hour. An unpaired board sleeps for 24 hours after 3 minutes without commissioning. It never sleeps during a pairing attempt, and a failed attempt gives it another 3 minutes.
- For new subscriptions EnvMon requests a maximum reporting interval of one hour. It wakes early to allow for reconnection. An existing subscription with a shorter interval can cause more frequent radio wakeups.
- During deep sleep the device cannot answer reads. The SDK has subscription persistence enabled and no Matter ICD server. [Deep sleep resets the working state](https://docs.espressif.com/projects/esp-idf/en/stable/esp32c6/api-reference/system/sleep_modes.html) and [Matter reconnection costs energy](https://github.com/espressif/esp-matter/discussions/1349). The battery build caches the most recent subscriber’s IPv6 address and port in NVS to speed up discovery after wake. Matter still authenticates the controller. An address change or controller restart may interrupt reporting until a new subscription is established. If needed, keep the board awake over USB and reload the Matter connection. Full battery life has not yet been tested. The [Matter over Thread and Zigbee power measurements](docs/power-measurement-2027-01-01.md) include battery life estimates based on a small number of measured wakeups.

To test, check for a changed reading in Home Assistant after two measurement cycles, then press D2 after another change. Verify that updates continue across multiple sleeps and after a border router restart. If the device stays unavailable, connect USB to a computer and press D2 to allow Home Assistant to subscribe again. The always-on build remains available with the same pairing. See the [power measurement checklist](docs/low-power.md#matter-over-thread-on-battery).

## Zigbee features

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

## Zigbee in Home Assistant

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

## Zigbee battery power notes

Background, design decisions and remaining hardware checks are in [docs/low-power.md](docs/low-power.md).

A report is sent when at least one of these is true:

| Condition | Setting | Default |
| --- | --- | --- |
| Temperature changed | `MONITOR_REPORT_TEMP_DELTA_C` | 0.3 °C |
| Humidity changed | `MONITOR_REPORT_HUMIDITY_DELTA_PCT` | 2 % |
| Pressure changed | `MONITOR_REPORT_PRESSURE_DELTA_HPA` | 1 hPa |
| Heartbeat | `MONITOR_REPORT_HEARTBEAT_S` | 1 h |

Changes are sent at most every `MONITOR_REPORT_MIN_INTERVAL_S` (10 min). Battery, RSSI and TX power follow along every `MONITOR_DIAGNOSTICS_INTERVAL_S` (6 h).

### Measured consumption

Measured on 2027-01-01 with CurrentRanger R3 on `esp32c6_zigbee_ed`, with the XIAO USB cable disconnected. The 20-minute capture contained two local measurements and two reports. Local charge is corrected for the startup spike at the current-range switch. See the [measurement report](docs/power-measurement-2027-01-01.md#zigbee) for method and uncertainty.

| Item | Measured | 24 reports/day | 144 reports/day |
| --- | ---: | ---: | ---: |
| Idle, including battery divider | 31.7 µA | 278 mAh/year | 278 mAh/year |
| Local measurements | 38 ms, 0.23 µAh | 22 mAh/year (264) | 12 mAh/year (144) |
| Reports | 0.60 s, 10.8 µAh | 95 mAh/year (24) | 568 mAh/year (144) |
| **Total** | | **about 395 mAh/year** (1.08 mAh/day) | **about 860 mAh/year** (2.35 mAh/day) |

Raw integration without removing the startup spike gives 517 and 956 mAh/year. CurrentRanger also toggled between its nA and µA ranges while idle, so the idle figure includes range-switch transients and is preliminary. Allow for self-discharge and unusable capacity as well. Verify the idle current and spikes with a known load or a fixed range, and collect more reports, before relying on the numbers for battery sizing.

### Hardware

- Replace the 220k/220k battery divider with 1M/1M and add 100 nF from `D0` to GND: 2 µA instead of 9 µA.
- Use a BME280 board without a power LED. The LED alone draws more than everything else combined.
- Power the BME280 from 3V3. The regulator on 5 V breakout boards adds its own quiescent current.
- A weak signal makes rejoining slow, which is what costs the most. Place a router nearby or use an external antenna.

## Zigbee link metrics reporting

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
