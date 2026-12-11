# ASA Analog Signature Analyzer — Projektdokumentation

## Was ist das?

Ein kompaktes **Analog-Signatur-Analysegerät** (ASA / V/I-Tester) auf Basis eines **ESP32 (NodeMCU-32S)**. Das Gerät speist spannungslose Bauteile mit einem strombegrenzten Sinussignal und zeichnet die Beziehung zwischen Spannung und Strom als Kurve auf einem **ILI9341-TFT** (X = Spannung, Y = Strom).

Kommerziell bekannt wurde das Prinzip vor allem durch Geräte wie den *Huntron Tracker*. Diese Implementierung ist bewusst DIY: Waveform Click (AD9833), OpAmp-Frontend, Bereichsschalter, 3D-gedrucktes Gehäuse.

## Prinzip

Ohne Betriebsspannung am Prüfling (DUT):

| Achse | Größe | grob |
| --- | --- | --- |
| X | Spannung über dem DUT | V<sub>DUT</sub> − V<sub>REF</sub> |
| Y | Strom durch das DUT | (V<sub>DRV</sub> − V<sub>DUT</sub>) / R<sub>Bereich</sub> |

Die Anregung liegt bei typisch **2 Vpp**, zentriert um **1,65 V**. Der schwarze Messanschluss ist **Vref**, nicht Masse.

Typische Signaturen:

- Widerstand → Gerade durch den Ursprung  
- Kondensator → Ellipse (Strom eilt voraus)  
- Spule → Ellipse andersherum  
- Diode → Knick in einem Quadranten  
- Kurzschluss → senkrechte Linie  
- Offen → waagrechte Linie  

Im komplexen Bereich gilt: **U̲ = I̲ · Z̲** mit **Z̲ = R + jX**.

## Inhalt dieses Repositories

| Ordner | Inhalt |
| --- | --- |
| [`hardware/`](../hardware/) | KiCad-Projekt **ASA_board_rev1.1**, Fertigungsdaten, STEP, Bibliothek |
| [`software/`](../software/) | Arduino-Sketch **ASA_Tester** FW V1.1 inkl. Web-UI |
| [`enclosure/`](../enclosure/) | Letztgültige STL/3MF + Generatorskript |
| [`pictures/`](../pictures/) | Fotos und Renderings |

## Schnellstart

1. Platine nach KiCad/BOM bestücken (NodeMCU-32S, Waveform Click, ILI9341, OpAmp, Drehschalter, Taster, Buchsen).
2. Sketch flashen (Bibliotheken: Adafruit GFX, Adafruit ILI9341).
3. Gehäuse drucken und zusammenbauen (M3×16 Senkkopf).
4. Kalibrierung: Offen, RV1 auf **Vpp = 2,00 V**, Bereichsschalter und Display-Range übereinstimmen lassen.

## Sicherheit

Nur **spannungslose** Bauteile prüfen. Elkos vorher entladen. Keine Netzspannung, keine betriebene Schaltung.

## Versionen

| Teil | Stand |
| --- | --- |
| Platine | rev 1.1 (2026/10) |
| Firmware | V1.1 (2026/12) |
| Gehäuse | aktuelle STL-Ausgabe aus `asa_enclosure.py` |
