# HAN reader XIAO ESP32-C6, rev B

![Rev B](HAN-XIAO-C6-revB-3D-front.png)

Carrier board for the HAN port on Aidon (and Kaifa) meters, powered by the meter over
M-Bus. Everything is assembled by JLCPCB, including the XIAO and the RJ45 jack.
Firmware: [../../firmware](../../firmware) (Matter over Thread), with the settings listed at the end.

The board is 86 × 28 mm, with USB-C (XIAO) at one end and the RJ45 jack at the other.
The power section can be measured and adjusted on the first board without wasting the
other four.

## How it works

```
HAN (RJ45 pins 1+2) ─┬─ TVS SMAJ36CA
                     ├─ 220 Ω ─ TSS721A ─ TX ─ 1 kΩ ─ XIAO D10 (GPIO18)
                     └─ rectifier (4 × 1N4148W)
                           └─ current limiter ≈ 20 mA (BCX56 + MMBT3904, 33 Ω)
                                 └─ 220 µF / 35 V (energy storage)
                                       └─ AP63203 buck 3.3 V ─ XIAO 3V3 and TSS721 BAT
```

* **Current limiter:** about 18–22 mA. With the TSS721A (about 1.5 mA) the total is about
  22 mA, well below Aidon's limit of 30 mA. Aidon switches the port off for one minute if
  the limit is exceeded for more than 50 µs.
* **Energy storage:** C7 (220 µF at about 21 V) covers the radio peaks.
* **Undervoltage lockout:** the buck starts at about 16.6 V on C7 and stops at about
  9.4 V (R5 = 1.5 MΩ, R6 = 100 kΩ). The ESP gets enough energy to start, and it does not
  end up in an on/off loop if the bus is weak.
* **TSS721A** is receive only. RX is tied high and RXI low, so the board never transmits
  on the bus.

### Requirements

* **The bus voltage must be at least about 19 V.** Aidon is normally about 24 V.
* **Kamstrup supplies only 6 mA** from the HAN port, which is too little. On Kamstrup the
  board needs USB power.
* USB and HAN can be connected at the same time.

## Power budget (measured with PPK2)

Measured on the Beetle ESP32-C6 with the same firmware and a TSS721 module, December 2026:

| Situation | Thread TX power | Average | Peaks |
|---|---|---|---|
| Normal operation | 20 dBm | ≈ 65 mA | ≈ 350 mA, 7–11 ms per transmission |
| First ≈ 2 min after power-up (Home Assistant reconnects) | 20 dBm | ≈ 99 mA | up to 440 mA |
| Normal operation | 10 dBm | ≈ 63 mA | ≈ 210 mA |

The figures were measured on the 5 V side of the Beetle (linear regulator, charge circuit
and LED included), so the 3.3 V current is slightly lower. The ≈ 60 mA baseline is the
802.15.4 receiver, which is always on.

The board can supply about 105 mA at 3.3 V (20 mA × 21 V through an 85 % efficient buck).

* **At 20 dBm** the reconnect phase uses almost all of it for two minutes, which C7 cannot
  cover. After every power loss the board would risk a restart loop.
* **At 10 dBm** both the average and the peaks are well within the budget. C7 covers the
  peaks and the RF calibration at start-up with about 2× margin.

**Use 10 dBm** (`CONFIG_HAN_THREAD_TX_POWER=10`). Check the link quality with the board in
the closed fuse cabinet, and only raise it if needed.

## Ordering from JLCPCB

Files in [jlcpcb/](jlcpcb):
* `HAN-XIAO-C6-revB-JLCPCB-gerbers.zip`
* `HAN-XIAO-C6-revB-BOM-JLCPCB.csv`
* `HAN-XIAO-C6-revB-CPL-JLCPCB.csv`

PCB: 2 layers, 1.6 mm, lead-free HASL, Remove Mark.
PCB Assembly: Top Side, **Confirm Parts Placement: Yes**.

Check in the placement view:
* **U1 (XIAO):** USB-C towards the left board edge (marked USB). JLCPCB has no 3D model
  for the XIAO, so it may only show the footprint.
* **J1 (RJ45):** opening towards the right board edge (marked HAN). Pins and plastic pegs
  must line up with the holes.
* **C7:** plus (+) towards the lower side.
* **D2–D5:** cathode band on the left pad.
* **U2, U3, Q1, Q2:** pin 1 at the triangle on the silkscreen.

**AP63203WU-7 (U3):** JLCPCB has shown a shortfall for it, while LCSC has had it in stock.
Pre-order it from LCSC into your JLCPCB parts library before ordering the assembly. It is
marked "not recommended for new designs", which does not matter for five boards.

| Ref | Part | JLCPCB # |
|---|---|---|
| U1 | Seeed XIAO ESP32C6 | C27675191 |
| U2 | TSS721ADR | C34958 |
| U3 | AP63203WU-7 | C780769 |
| Q1 | BCX56-16 | C100026 |
| Q2 | MMBT3904 | C20526 |
| D1 | SMAJ36CA | C113968 |
| D2–D5 | 1N4148W | C81598 |
| J1 | RJ45 Connfly DS1128-09-S8B8S | C77851 (alternative C86578) |
| L1 | SWPA5040S4R7MT 4.7 µH | C48496 |
| C7 | 220 µF 35 V 8×10.5 | C88819 |
| C8 | 10 µF 50 V 1206 | C13585 |
| C4, C10, C11 | 22 µF 25 V 1206 | C12891 |
| C5, C6, C9, C12, C13 | 100 nF 0603 | C14663 |
| R1, R2 | 220 Ω | C22962 |
| R3 | 33 Ω | C23140 |
| R4 | 33 kΩ | C4216 |
| R5 | 1.5 MΩ | C4172 |
| R6 | 100 kΩ | C25803 |
| R7 | 30 kΩ | C22984 |
| R8, R9 | 1 kΩ | C21190 |

## Test points and cuttable jumpers

| | What | Use |
|---|---|---|
| JP1 | 3V3 from buck → XIAO and TSS721 | Cut to test the buck alone, or to measure the current out of it with a PPK2 in ampere meter mode |
| JP2 | rectifier → current limiter | Cut to measure the input current from the HAN port (ammeter across the pads) |
| TP1 | GND | |
| TP2 | VCAP (across C7) | Should be about 21–22 V |
| TP3 | HAN RX | Logic analyser / scope |
| TP4 | VBR (after the rectifier) | |

The jumpers are bridged in copper from the factory. Cut between the pads with a scalpel,
and close them again with a blob of solder.

## First test

1. **USB only:** flash the firmware and check that it comes up.
2. **HAN only:** TP2 should rise to about 21–22 V, then 3.3 V comes up. No restarts in
   Home Assistant over a few hours means the power budget holds. Test after a power loss
   too (unplug the HAN cable for a minute): it should reconnect without restart loops.
3. If something is wrong in the power section, cut JP1. The XIAO and TSS721 then run on
   USB, and the power section can be debugged on its own.

## Firmware settings for this board

In `idf.py menuconfig` → **HAN reader** (or `sdkconfig`):

| Setting | Value |
|---|---|
| `CONFIG_HAN_UART_RX_GPIO` | `18` (D10) |
| `CONFIG_HAN_THREAD_TX_POWER` | `10` |
| `CONFIG_HAN_LED_GPIO` | `-1` (LED off, saves current) |
| XIAO ESP32-C6 antenna | Built-in antenna (`CONFIG_HAN_XIAO_ANTENNA_INTERNAL=y`) |

The antenna setting drives the XIAO's RF switch (GPIO3 low enables it, GPIO14 selects
built-in or U.FL). Leave it at "Not a XIAO" on other boards.

## Files

* `HAN-XIAO-C6-revB.kicad_pcb`: the KiCad 7 board, generated by
  [../scripts/build_revB.py](../scripts) (placement, routing, ground planes).
* `jlcpcb/`: gerbers, BOM and CPL for JLCPCB.
* `preview.png`: top and bottom copper with silkscreen.
* `HAN-XIAO-C6-revB-3D-*.png`: 3D renders. The XIAO and the RJ45 jack are simplified boxes
  (no 3D models available); all other parts use the KiCad models.
* DRC: 0 electrical errors and 0 unconnected pads. The remaining items are cosmetic warnings
  about the silkscreen and overlapping courtyards with no physical collision.
