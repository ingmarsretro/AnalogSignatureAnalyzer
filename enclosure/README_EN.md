# Enclosure — latest release

Two shells for PCB **ASA_board_rev1.1** (outline ≈ 99.1 × 140.9 mm, 5 mm corner radius), plus button caps, range knob and flush inlay labels.

## Files

| File | Part |
| --- | --- |
| `unterschale.stl` | Bottom shell, board stands, M3 countersinks |
| `oberschale.stl` | Top shell with display window, buttons, rotary, jacks (no raised text) |
| `beschriftung.stl` | Flush inlay lettering for a second filament colour |
| `tasten.stl` | Four caps for the THT tactile switches |
| `drehknopf.stl` | Range-switch knob, 3.3 mm bore |
| `oberschale.3mf` | Ready 3MF object when available |
| `asa_enclosure.py` | Generator script (Python / manifold3d) |

Regenerate: `python asa_enclosure.py`

## Orientation

Top view, component side, display up:

```
        Vref              Vdut
   +-------------------------------+
   |         Display window        |
   |  ASA Analog Signature Analyzer|
   |         ingmarsretro          |
   |        100R 1k 10k 100k open  |
   |  F-  F+  range  hold   (knob)|
   +-------------------------------+
```

## Features

- **Display:** 65 × 47.5 mm opening, 70 × 50 mm recess; display raised on J2/J3.
- **Buttons:** F−, F+, range, hold (THT only; unused SMD footprints have no holes).
- **Rotary:** Ø 14 mm opening, scale 100R / 1k / 10k / 100k / open.
- **Transition:** S-curve from display plane to control plane; NodeMCU under a roof island.
- **Labels:** 0.8 mm flush inlay for dual-colour print (`oberschale.stl` + `beschriftung.stl` as one object in Bambu Studio).
- **Jacks:** Ø 13 mm in the front wall (Vref/Vdut).
- **USB:** 12 × 7 mm slot on the NodeMCU side.
- **RV1 / SMA:** no external access / no cut-out.

## Assembly

Four **M3×16** countersunk screws from below through the bottom shell and board holes (H1–H4) into the top-shell posts (2.6 mm pilot). Board sits on 4 mm bosses (clearance for solder pins).

## Print tips

Bambu Lab A1 or similar: ASA/PETG, 0.2 mm layer, 0.4 mm nozzle, 3 walls, 15 % infill.

- Bottom: floor on the bed, no supports.  
- Top: outside up; load `beschriftung.stl` with the same origin, assign second colour; supports for posts/curves.  
- Caps and knob: cap facing up.
