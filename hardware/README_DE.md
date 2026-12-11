# Hardware — ASA Board rev 1.1

## Überblick

Trägerplatine für:

- **NodeMCU-32S** (ESP32, 38 Pin)
- **MIKROE Waveform Click** (AD9833 + AD5227, mikroBUS)
- **2,8″ ILI9341 TFT** auf Stiftleisten J2/J3
- Analoges Frontend (**TLV2372**), Bereichsschalter **SW1**, Messbuchsen **Vref / Vdut**
- Taster F− / F+ / range / hold

Projekt öffnen: [`kicad/ASA_board_rev1.1.kicad_pro`](kicad/ASA_board_rev1.1.kicad_pro)

## Dateien

| Datei / Ordner | Beschreibung |
| --- | --- |
| `kicad/ASA_board_rev1.1.kicad_pro` | KiCad-Projekt |
| `kicad/ASA_board_rev1.1.kicad_sch` | Schaltplan |
| `kicad/ASA_board_rev1.1.kicad_pcb` | Layout |
| `kicad/board.step` | 3D-Modell der Platine |
| `kicad/production/` | BOM, Positionen, Gerber-ZIP (rev 1.1) |
| `kicad/libraries/` | Footprint/Symbol NodeMCU-32S |

## Analogpfad (Kurz)

1. Waveform Click liefert Sinus (SMA/Ausgang → Signaleingang der Analogstufe).
2. AC-Kopplung und Verstärkung/Zentrierung auf ca. **2 Vpp** um **1,65 V** (U1, RV1).
3. Bereichswiderstände über **SW1**: 100 Ω / 1 kΩ / 10 kΩ / 100 kΩ (+ open).
4. ADC-Kanäle (nach 1 kΩ + BAT54S-Clamp): **VDUT**, **VDRV**, **VREF**.

Messung:

- X = V<sub>DUT</sub> − V<sub>REF</sub>  
- Y = (V<sub>DRV</sub> − V<sub>DUT</sub>) / R<sub>Bereich</sub>  

Schwarzer Anschluss = **Vref (1,65 V)**, nicht GND.

## Pinbelegung ESP32 (Firmware)

| Funktion | GPIO |
| --- | --- |
| AD9833 SDATA | 13 |
| AD9833 SCLK | 14 |
| AD9833 FSYNC | 21 |
| AD5227 CS (Amplitude) | 16 |
| TFT SCK / MOSI / MISO | 18 / 23 / 19 |
| TFT CS / DC / RST | 5 / 22 / 4 |
| ADC VDUT / VDRV / VREF | 34 / 35 / 32 |
| Taster F+ / F− / range / hold | 25 / 26 / 27 / 33 |

AD9833 läuft auf **HSPI** (SPI-Mode 3), Display auf **VSPI** — getrennte Busse wegen unterschiedlicher SPI-Modi.

## Versorgung

- OpAmp bevorzugt von **5 V** (DevKit), damit der 100-Ω-Bereich (~10 mA Peak) sauber speist.
- DDS, Display, Teiler und ADC-Clamps von **3,3 V**.
- Alle Massen zusammenführen.

## BOM (Auszug)

Vollständig: [`kicad/production/bom.csv`](kicad/production/bom.csv)

Wichtige Positionen: TLV2372 (U1), NodeMCU-32S (U2), Waveform Click (mikroBUS), ILI9341, SW1 (NKK NR01 / SP5T), vier THT-Taster, Cliff-Bananenbuchsen, BAT54S-Clamps, RV1 (Trim 20 kΩ).

## Fertigung

Im Ordner `kicad/production/`:

- `ASA_board_rev1.1.zip` — Fertigungsdaten
- `bom.csv`, `positions.csv`, `designators.csv`, `netlist.ipc`

## Hinweise

- Nur spannungslose Prüflinge. Elkos entladen.
- RV1 vor dem Schließen des Gehäuses auf 2 Vpp (offen) einstellen — kein Außengriff.
- Display-Range im Sketch und Position von SW1 müssen übereinstimmen; der ESP32 schaltet den Widerstand nicht elektrisch um.
