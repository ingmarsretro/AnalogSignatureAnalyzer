# Hardware — ASA Board rev 1.1

## Overview

Carrier PCB for:

- **NodeMCU-32S** (ESP32, 38-pin)
- **MIKROE Waveform Click** (AD9833 + AD5227, mikroBUS)
- **2.8″ ILI9341 TFT** on headers J2/J3
- Analogue front end (**TLV2372**), range switch **SW1**, banana jacks **Vref / Vdut**
- Buttons F− / F+ / range / hold

Open the project: [`kicad/ASA_board_rev1.1.kicad_pro`](kicad/ASA_board_rev1.1.kicad_pro)

## Files

| File / folder | Description |
| --- | --- |
| `kicad/ASA_board_rev1.1.kicad_pro` | KiCad project |
| `kicad/ASA_board_rev1.1.kicad_sch` | Schematic |
| `kicad/ASA_board_rev1.1.kicad_pcb` | PCB layout |
| `kicad/board.step` | Board 3D model |
| `kicad/production/` | BOM, positions, Gerber ZIP (rev 1.1) |
| `kicad/libraries/` | NodeMCU-32S footprint/symbol |

## Analogue path (short)

1. Waveform Click provides the sine (SMA/output → analogue input stage).
2. AC coupling and gain/offset to about **2 Vpp** around **1.65 V** (U1, RV1).
3. Range resistors via **SW1**: 100 Ω / 1 kΩ / 10 kΩ / 100 kΩ (+ open).
4. ADC channels (after 1 kΩ + BAT54S clamp): **VDUT**, **VDRV**, **VREF**.

Measurement:

- X = V<sub>DUT</sub> − V<sub>REF</sub>  
- Y = (V<sub>DRV</sub> − V<sub>DUT</sub>) / R<sub>range</sub>  

Black jack = **Vref (1.65 V)**, not GND.

## ESP32 pin map (firmware)

| Function | GPIO |
| --- | --- |
| AD9833 SDATA | 13 |
| AD9833 SCLK | 14 |
| AD9833 FSYNC | 21 |
| AD5227 CS (amplitude) | 16 |
| TFT SCK / MOSI / MISO | 18 / 23 / 19 |
| TFT CS / DC / RST | 5 / 22 / 4 |
| ADC VDUT / VDRV / VREF | 34 / 35 / 32 |
| Buttons F+ / F− / range / hold | 25 / 26 / 27 / 33 |

AD9833 runs on **HSPI** (SPI mode 3), display on **VSPI** — separate buses because of different SPI modes.

## Power

- Prefer **5 V** for the op-amp (DevKit pin) so the 100 Ω range (~10 mA peak) has headroom.
- Power DDS, display, divider and ADC clamps from **3.3 V**.
- Tie all grounds together.

## BOM (excerpt)

Full list: [`kicad/production/bom.csv`](kicad/production/bom.csv)

Key parts: TLV2372 (U1), NodeMCU-32S (U2), Waveform Click (mikroBUS), ILI9341, SW1 (NKK NR01 / SP5T), four THT buttons, Cliff banana jacks, BAT54S clamps, RV1 (20 kΩ trim).

## Fabrication

In `kicad/production/`:

- `ASA_board_rev1.1.zip` — fab package
- `bom.csv`, `positions.csv`, `designators.csv`, `netlist.ipc`

## Notes

- Unpowered DUTs only. Discharge capacitors first.
- Trim RV1 for 2 Vpp open-circuit before closing the case — no external access.
- On-screen range and SW1 position must match; the ESP32 does not switch the sense resistor electrically.
