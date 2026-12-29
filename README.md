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

## Quick start

```bash
cp tools/han-build.local.example tools/han-build.local   # build host, OTA token, USB host
tools/han-build.sh -u beetle      # first flash over USB
tools/han-build.sh -l beetle      # log over the network
tools/han-build.sh -o beetle      # later updates over the network
```

Adding the device to Home Assistant, wiring and troubleshooting: [firmware/README.md](firmware).

## Licence

Hardware (boards and production files): CERN-OHL-P v2, see [LICENSE](LICENSE).
Firmware and scripts: MIT, see [LICENSE-SCRIPTS](LICENSE-SCRIPTS).
