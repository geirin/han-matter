# HAN reader XIAO ESP32-C6 + Matter over Thread

A HAN port reader for Norwegian Aidon (and Kaifa) electricity meters that is powered by the
meter itself and talks to Home Assistant over **Matter over Thread**: no MQTT broker, no Wi-Fi,
no Zigbee and no power supply in the fuse cabinet.

- Carrier board with a Seeed XIAO ESP32-C6, a TSS721A M-Bus receiver and a power supply that
  runs from the HAN port (about 20 mA at 24 V). Fully assembled by JLCPCB, no soldering.
- Firmware based on ESP-IDF and esp-matter: power, energy, voltage and current per phase as
  Matter Electrical Sensor endpoints, ready for the Home Assistant Energy dashboard.
- Log and firmware updates over Thread, so the board can stay mounted in the cabinet.

![Rev B](hardware/rev-B/HAN-XIAO-C6-revB-3D-front.png)

## Status

| Part | Status |
|---|---|
| [Firmware](firmware) | In daily use on a Beetle ESP32-C6 with a TSS721 module, powered over USB |
| [Board rev A](hardware/rev-A) | Superseded by rev B, not built |
| [Board rev B](hardware/rev-B) | Ready to order; waiting for the AP63203 buck converter at JLCPCB |

The power budget of rev B is based on measurements with a Nordic PPK2, see
[hardware/rev-B](hardware/rev-B#power-budget-measured-with-ppk2).

## Layout

| Folder | Contents |
|---|---|
| [firmware/](firmware) | ESP-IDF + esp-matter project, board settings in `firmware/boards/`, decoder tests |
| [tools/](tools) | `han-build.sh`: build on a Linux host, flash over USB or update over the network |
| [hardware/rev-*](hardware) | KiCad boards, JLCPCB files, previews |
| [hardware/scripts/](hardware/scripts) | Scripts that generate the boards and the production files |

## Building and flashing

Everything goes through [tools/han-build.sh](tools/han-build.sh), which builds, flashes over USB,
updates over the network and shows the log. It works on a single machine, and can also split the
work over up to three machines when that is more practical.

| Role | What it needs | Setting in `tools/han-build.local` |
|---|---|---|
| **Workstation** (runs the script) | bash, rsync, curl, nc; IPv6 route to the Thread network for `-o`/`-l`/`-i` | – |
| **Build host** | ESP-IDF v5.5.5 + esp-matter v1.5 (see [firmware/README.md](firmware)) | `BUILDER` (empty = build on the workstation) |
| **USB host** (the board is plugged in here) | esptool | `USB_HOST` (empty = USB on the workstation) |

Typical setups:

* **One machine** (Linux, or macOS with ESP-IDF installed): leave `BUILDER` and `USB_HOST` empty.
* **Build host + workstation:** ESP-IDF and esp-matter take several GB and build best on Linux, so
  the build can run on a Linux VM or server while you work on a laptop. The script syncs
  `firmware/` over ssh, builds there and fetches the image.
* **Separate USB host:** the board is plugged into another machine, for example a Raspberry Pi
  next to the meter that also keeps a serial log. The script copies the image there and runs
  esptool over ssh. The workstation is the only machine that needs to reach the others, so the
  build host and the USB host can be on different networks.

After the first USB flash the USB host is no longer needed: `-o` updates over Thread and `-l`
shows the log, directly from the workstation.

```bash
cp tools/han-build.local.example tools/han-build.local   # hosts (optional) and the token
tools/han-build.sh -u beetle      # first flash over USB
tools/han-build.sh -l beetle      # log over the network
tools/han-build.sh -o beetle      # later updates over the network
```

Adding the device to Home Assistant, wiring and troubleshooting: [firmware/README.md](firmware).

## Licence

Hardware (boards and production files): CERN-OHL-P v2, see [LICENSE](LICENSE).
Firmware and scripts: MIT, see [LICENSE-SCRIPTS](LICENSE-SCRIPTS).
