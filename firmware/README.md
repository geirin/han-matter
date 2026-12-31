# HAN reader with Matter over Thread

Firmware for an ESP32-C6 that reads the HAN port of a Norwegian Aidon meter
through a TSS721 M-Bus receiver and makes the readings available in Home
Assistant over **Matter over Thread**. No MQTT broker, no Wi-Fi and no Zigbee.

Supported boards, each with its settings in `boards/`:

| Board | File | Notes |
|---|---|---|
| DFRobot Beetle ESP32-C6 (DFR1117) with a TSS721 module | `boards/beetle.defaults` | Powered over USB. HAN RX on GPIO17 |
| HAN reader PCB rev B (Seeed XIAO ESP32-C6) | `boards/xiao-revb.defaults` | Powered from the HAN port. HAN RX on GPIO18 (D10), built-in antenna, 10 dBm |

The board is built at [../hardware](../hardware).

## What shows up in Home Assistant

| Endpoint | Contents |
|---|---|
| 1 – whole installation | Power (W, positive = buying from the grid, negative = selling), reactive power, imported and exported energy (kWh) |
| 2 – L1 | Voltage (V), current (A) |
| 3 – L2 | Voltage (V), current (A) |
| 4 – L3 | Voltage (V), current (A) |

The energy sensors can be used directly in the Energy dashboard. Aidon sends the
energy counters once an hour, power about every 2.5 seconds, and voltage and
current every 10 seconds.

The phases show up as three identical devices. Rename the entities in Home
Assistant (e.g. "Voltage L1"). Endpoint 2 is L1, 3 is L2 and 4 is L3.
The phase endpoints can be disabled in `menuconfig`.

The phase endpoints also have a power entity. It stays "unknown" on Norwegian
Aidon meters, because they do not send power per phase (Swedish Aidon meters do).

**Entities when the device is added:** power, voltage and current start at 0
instead of "unknown", so Home Assistant creates all entities at once. Values the
meter turns out not to send (for example L2 current on an IT grid) switch to
"unknown" after the first full list. The energy counters are stored in flash and
published at boot. On a brand-new device they appear only after the first hourly
reading, so wait for one full hour before adding it if you want the energy
entities right away.

## Device information

Vendor name, product name and hardware version are set in
`main/CHIPProjectConfig.h`. The Vendor ID and Product ID stay at the Matter test
values (0xFFF1/0x8000), because the device uses the Matter test DAC issued for
those IDs.

## Wiring (Beetle ESP32-C6)

```
 Aidon HAN (RJ45)            TSS721 module                Beetle ESP32-C6
 ────────────────            ─────────────                ───────────────
 pin 1  ─────────────────── M-Bus  (polarity
 pin 2  ─────────────────── M-Bus   does not matter)
                             VCC   ──────────────────────  3V3
                             GND   ──────────────────────  GND
                             TX    ──────────────────────  GPIO17 (labelled RX)
                             RX    (not connected)
```

* Use a regular network cable with one end cut off. Pins 1 and 2 are usually
  orange/white and orange (T568B), but measure rather than trust the colours.
* Check the labels on your module. Some AliExpress modules name the pins
  `TXD`/`RXD` as seen from the module, others as seen from the receiver. The
  *data output* of the module goes to GPIO17. If you get no data, try the other pin.
* The HAN port must be enabled by the grid company (ordered on their customer page).
* The M-Bus voltage is 24 V SELV and safe to work with, but do not connect it
  to the ESP pins.

## Build and flash

Requires Linux, macOS or WSL2.

### 1. Install ESP-IDF v5.5.5 and esp-matter v1.5

```bash
mkdir -p ~/esp && cd ~/esp
git clone -b v5.5.5 --recursive --depth 1 --shallow-submodules https://github.com/espressif/esp-idf.git
cd esp-idf && ./install.sh esp32c6 && cd ..

git clone -b release/v1.5 https://github.com/espressif/esp-matter.git
cd esp-matter
git checkout 83f476dc583fb2be89a4b278479f71dfa6caab27
git submodule update --init --depth 1
cd connectedhomeip/connectedhomeip
./scripts/checkout_submodules.py --platform esp32 linux --shallow
cd ../..
. ../esp-idf/export.sh
./install.sh
```

This downloads a few GB and takes a while the first time.

Tested versions:

| Component | Version |
|---|---|
| ESP-IDF | v5.5.5 |
| esp-matter | `release/v1.5` at commit `83f476dc583fb2be89a4b278479f71dfa6caab27` (the connectedhomeip submodule follows from this commit) |
| Managed components | locked in `dependencies.lock` |

### 2. Configuration

The configuration is `sdkconfig.defaults` (common) + `boards/<board>.defaults` (pins, antenna,
LED, transmit power) + a local file with the OTA token. Change settings in those files rather
than in `menuconfig`: the build script regenerates the `sdkconfig` from them when they change.
The options are described under `idf.py menuconfig` → **HAN reader**.

### 3. Build and flash with tools/han-build.sh

[../tools/han-build.sh](../tools/han-build.sh) builds (on this machine or a build host) and
flashes or updates. Copy `tools/han-build.local.example` to `tools/han-build.local` and set the
token, and optionally a build host and a machine for USB flashing. The possible setups are
described in the [main README](../README.md#building-and-flashing).

```bash
tools/han-build.sh beetle              # build only
tools/han-build.sh -u beetle           # build and flash over USB (this Mac, or USB_HOST)
tools/han-build.sh -o xiao-revb        # build and update over the network
tools/han-build.sh -l beetle           # device log over the network
tools/han-build.sh -i beetle           # version, uptime, partition and addresses
```

### Manual build

In every new terminal:

```bash
. ~/esp/esp-idf/export.sh
. ~/esp/esp-matter/export.sh
```

Then, in this folder:

```bash
idf.py -B build-beetle -D SDKCONFIG=build-beetle/sdkconfig \
  -D SDKCONFIG_DEFAULTS="sdkconfig.defaults;boards/beetle.defaults" build
idf.py -B build-beetle -p /dev/ttyACM0 flash monitor
```

On macOS the port is named something like `/dev/cu.usbmodem…`. If the board
will not flash: hold BOOT, press RST and release BOOT.

## Log and updates over the network

The device runs two small servers over Thread (IPv6), so it can be followed and updated where
it is mounted, without USB (`main/net_tools.*`):

| Port | Use |
|---|---|
| TCP 2323 | The device log. The client sends the token as its first line; the last 8 kB are sent first, then the log follows live |
| HTTP 8070 | `GET /info`: version, uptime, partition, heap and addresses. `POST /ota`: new app image. Both need the header `X-Token` |

* **Address:** use the device's IPv6 address in the border router's OMR prefix (the one that is
  routable from the local network, not the mesh-local `fd..` addresses). Home Assistant shows it in
  Matter Server, and the device logs all its addresses after joining Thread
  (`Thread address ...`, one line per address). Put it in `tools/han-build.local` as `DEVICE_<board>`. The Mac needs a
  route to that prefix through the border router (check with `ping6`).
* **Token:** the log, `/info` and `/ota` all need `CONFIG_HAN_NET_TOKEN`; without it they are
  disabled. `han-build.sh` writes it into the build directory on the build host from `NET_TOKEN`
  in `tools/han-build.local`, so it never ends up in the repository.
* **Who can connect:** every device in the Thread network, and hosts on the local network that the
  border router lets through. Thread encrypts the radio traffic, but the token itself is sent in
  clear text over TCP/HTTP, so this is meant for a home network, not the internet.
* **Signed images:** every image is signed at build time with `keys/ota-signing-key.pem`
  (RSA-3072), and the running app rejects OTA images (from `/ota` and from Matter OTA) that are not
  signed with the same key. The token alone is therefore not enough to install your own firmware.
  The key is not in git: keep a backup. Without it, a device can only be updated over USB. Hardware
  Secure Boot is off, so USB flashing still takes any image, and the bootloader does not check
  signatures at boot. The first signed image can be installed over OTA from an unsigned version.
* **Speed:** Thread is slow. An update of about 1.5 MB takes several minutes.
* **Rollback:** a new image boots as "pending verify" and is marked valid once it is attached to
  Thread (or is ready for commissioning). If it crashes first, or is not attached within
  5 minutes, the bootloader goes back to the previous image. This needs the bootloader built with
  `CONFIG_BOOTLOADER_APP_ROLLBACK_ENABLE`, so flash once over USB after updating to this version:
  OTA does not update the bootloader.
* **Power:** an update keeps the radio busy for minutes. On the HAN-powered board the receiver
  dominates (about 60 mA), so it stays within the budget, but test it on the bench first.

## Faults in Home Assistant

The device reports problems in the Matter General Diagnostics attribute
ActiveHardwareFaults (`main/diag_faults.*`). Home Assistant 2026.7 and later shows it as
the diagnostic sensor "Active hardware faults", disabled by default: enable it on the
device page (after an update that adds it, run Interview in Matter Server first).

| Fault | Reported as | When |
|---|---|---|
| No HAN data | Sensor | no valid frame for 60 s; cleared by the next one |
| Many invalid frames | Unspecified | 10 or more in the last 60 minutes |
| Low free heap | Unspecified | minimum free heap since boot below 100 kB (normal: about 225 kB); stays until restart |
| Restarted after a hang | Unspecified | for an hour after the HAN task watchdog restarted the device |

Each change is logged (`faults:` lines), and `/info` has the bits in `faults`. A fault is
the signal to start the network log and look closer.

## Adding it to Home Assistant

Prerequisites: the Matter integration is installed, you have a Thread border
router, and the phone has the Thread credentials from Home Assistant
(Companion app → Settings → Companion app → Troubleshooting → Sync Thread credentials).

1. In the Companion app: Settings → Devices & services → Add device →
   Add Matter device.
2. Scan the QR code from the log. After boot the device prints a link of the form
   `https://project-chip.github.io/connectedhomeip/qrcode.html?data=MT:...`;
   open it on a PC and scan. You can also enter the manual code **3497-011-2332**.
3. The app may ask whether you want to add an uncertified device. Answer yes:
   the firmware uses the Matter test certificates, which is normal for
   self-built devices.

**Factory reset:** hold the BOOT button for 5 seconds.

## What the log shows

```
I (…) han: HAN: GPIO17, 2400 baud, 8E1
I (…) han: P=2156 W  -P=0 W  U=229.0/225.7/228.0 V  I=6.50/1.90/1.40 A
I (…) han: Energy: import 47145.480 kWh, export 0.000 kWh (meter 7359992890497997, 2021-03-24 08:00)
```

Troubleshooting:

* **Nothing at all:** the HAN port is not enabled, wrong pin, or no contact on
  pins 1 and 2.
* **"Dropped frame … bad HCS / missing 0x7E" all the time:** wrong parity or
  inverted signal. Try "Invert the RX signal" in menuconfig.
* **"No valid data for 60 s":** the values in Home Assistant are set to
  "unknown" until data arrives again.

The Matter stack only logs errors (`CONFIG_CHIP_LOG_DEFAULT_LEVEL_ERROR` in
`sdkconfig.defaults`). For troubleshooting, change it to
`CONFIG_CHIP_LOG_DEFAULT_LEVEL_PROGRESS` and rebuild (the Matter SDK is then rebuilt, which
takes a while). `CONFIG_HAN_LOG_EVERY_FRAME=y` logs the power from every HAN frame.

## Testing the decoder on a PC

`test/run_tests.sh` builds the decoder with g++ and runs it on frame files (hex,
one frame per line). It has been tested against the Aidon samples in the
`frames/` folder of amsreader-firmware:

```bash
./test/run_tests.sh path/to/amsreader-firmware/frames/Aidon-*.raw
```

## Files

| File | Contents |
|---|---|
| `main/han_parser.*` | HDLC, DLMS and OBIS decoder. Plain C++ without ESP dependencies |
| `main/han_uart.*` | UART reading, frame assembly, LED, timeout and restart if the task hangs |
| `main/meter_endpoints.*` | Matter endpoints and clusters, value updates, stored energy counters |
| `main/CHIPProjectConfig.h` | Vendor and product name, hardware version |
| `main/net_tools.*` | Log server, `/info` and `/ota` over the network |
| `main/diag_faults.*` | Faults in Matter General Diagnostics (shown in Home Assistant as "Active hardware faults") |
| `main/energy_guard.h` | Holds back energy counter readings that go down or jump, until the next reading confirms them |
| `main/pin_check.h` | Build-time checks of the pin settings (clashes, USB, flash and antenna pins) |
| `main/app_main.cpp` | Startup, Thread setup, transmit power, antenna, rollback, factory reset button |
| `keys/` | OTA signing key (not in git) |
| `boards/` | Board-specific settings |
| `test/` | Decoder test on a PC |
