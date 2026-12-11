# ASA — Analog Signature Analyzer

ESP32-basiertes Analog-Signatur-Analysegerät (V/I-Tester) · ESP32-based analogue signature analyzer (V/I tester)

| | DE | EN |
| --- | --- | --- |
| Projektübersicht | [docs/README_DE.md](docs/README_DE.md) | [docs/README_EN.md](docs/README_EN.md) |
| Hardware (KiCad) | [hardware/README_DE.md](hardware/README_DE.md) | [hardware/README_EN.md](hardware/README_EN.md) |
| Software (Arduino) | [software/README_DE.md](software/README_DE.md) | [software/README_EN.md](software/README_EN.md) |
| Gehäuse / Enclosure | [enclosure/README_DE.md](enclosure/README_DE.md) | [enclosure/README_EN.md](enclosure/README_EN.md) |
| Bilder / Pictures | [pictures/README_DE.md](pictures/README_DE.md) | [pictures/README_EN.md](pictures/README_EN.md) |

## Repository layout

```
hardware/     KiCad project ASA_board_rev1.1 + production files
software/     Arduino sketch ASA_Tester (FW V1.1)
enclosure/    Latest 3D-print STLs + generator script
pictures/     Photos and renders for documentation
docs/         Full project documentation (DE / EN)
```

## Quick start

1. Open `hardware/kicad/ASA_board_rev1.1.kicad_pro` in KiCad.
2. Flash `software/ASA_Tester/ASA_Tester.ino` with Arduino IDE (board: **ESP32 Dev Module**).
3. Print the parts in `enclosure/` (see enclosure README).
4. **Test unpowered parts only.** Discharge capacitors before connecting.

## Safety

The stimulus is a current-limited sine around a 1.65 V virtual ground (black probe = **Vref**, not chassis ground). Never connect live / powered circuits.

## Credits

ingmarsretro · board rev 1.1 · firmware V1.1 (2026/12)
