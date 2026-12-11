# Gehäuse — letztgültige Version

Zwei Schalen für die Platine **ASA_board_rev1.1** (Umriss ca. 99,1 × 140,9 mm, Eckenradius 5 mm), plus Tasten, Drehknopf und Inlay-Beschriftung.

## Dateien

| Datei | Teil |
| --- | --- |
| `unterschale.stl` | Boden, Platinenauflagen, Senkungen für M3 |
| `oberschale.stl` | Deckel mit Displayfenster, Tasten, Drehschalter, Buchsen (ohne erhabene Schrift) |
| `beschriftung.stl` | Bündige Inlay-Schrift für zweite Filamentfarbe |
| `tasten.stl` | Vier Kappen für die THT-Taster |
| `drehknopf.stl` | Knopf für Bereichsschalter, Bohrung 3,3 mm |
| `oberschale.3mf` | Fertiges Bambu-/3MF-Objekt (falls vorhanden) |
| `asa_enclosure.py` | Generatorskript (Python / manifold3d) |

Neu erzeugen: `python asa_enclosure.py`

## Orientierung

Draufsicht Bestückungsseite, Display oben:

```
        Vref              Vdut
   +-------------------------------+
   |         Displayfenster        |
   |  ASA Analog Signature Analyzer|
   |         ingmarsretro          |
   |        100R 1k 10k 100k open  |
   |  F-  F+  range  hold   (Dreh) |
   +-------------------------------+
```

## Merkmale

- **Display:** Öffnung 65 × 47,5 mm, Fassung 70 × 50 mm; Display auf J2/J3 erhöht.
- **Taster:** F−, F+, range, hold (nur THT; SMD-Footprints ohne Loch).
- **Drehschalter:** Ø 14 mm Öffnung, Skala 100R / 1k / 10k / 100k / open.
- **Übergang:** S-Kurve Display→Bedienebene; NodeMCU unter Dachinsel.
- **Beschriftung:** 0,8 mm Inlay für Zweifarbdruck (`oberschale.stl` + `beschriftung.stl` in Bambu Studio als ein Objekt).
- **Buchsen:** Ø 13 mm in der Stirnwand (Vref/Vdut).
- **USB:** Schlitz 12 × 7 mm an der NodeMCU-Seite.
- **RV1 / SMA:** kein Außengriff bzw. kein Durchbruch.

## Zusammenbau

Vier Senkkopfschrauben **M3×16** von unten durch Unterschale und Platinenbohrungen (H1–H4) in die Pfosten der Oberschale (vorbohrt 2,6 mm). Platine auf 4 mm Domen (Freiraum für Lötstifte).

## Druckempfehlung

Bambu Lab A1 o. ä.: ASA/PETG, 0,2 mm Schicht, 0,4 mm Düse, 3 Perimeter, 15 % Füllung.

- Unterschale: Boden aufs Bett, ohne Stützen.  
- Oberschale: Außenseite oben; `beschriftung.stl` mit gleicher Origin laden, zweite Farbe; Stützen für Pfosten/Rundung.  
- Tasten und Knopf: Kappe nach oben.
