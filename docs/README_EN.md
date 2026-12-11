# ASA Analogue Signature Analyzer — Project documentation

## What is it?

A compact **analogue signature analyzer** (ASA / V/I tester) built around an **ESP32 (NodeMCU-32S)**. It drives unpowered components with a current-limited sine wave and plots voltage versus current on an **ILI9341 TFT** (X = voltage, Y = current).

The method is known commercially from instruments such as the *Huntron Tracker*. This implementation is DIY: Waveform Click (AD9833), op-amp front end, range switch, 3D-printed enclosure.

## Principle

No supply voltage is applied to the device under test (DUT):

| Axis | Quantity | Approx. |
| --- | --- | --- |
| X | Voltage across the DUT | V<sub>DUT</sub> − V<sub>REF</sub> |
| Y | Current through the DUT | (V<sub>DRV</sub> − V<sub>DUT</sub>) / R<sub>range</sub> |

Stimulus is typically **2 Vpp**, centered on **1.65 V**. The black probe is **Vref**, not chassis ground.

Typical signatures:

- Resistor → straight line through the origin  
- Capacitor → ellipse (current leads)  
- Inductor → ellipse the other way  
- Diode → knee in one quadrant  
- Short → vertical line  
- Open → horizontal line  

In the complex domain: **V̲ = I̲ · Z̲** with **Z̲ = R + jX**.

## Repository contents

| Folder | Contents |
| --- | --- |
| [`hardware/`](../hardware/) | KiCad project **ASA_board_rev1.1**, fab files, STEP, library |
| [`software/`](../software/) | Arduino sketch **ASA_Tester** FW V1.1 including web UI |
| [`enclosure/`](../enclosure/) | Latest STL/3MF + generator script |
| [`pictures/`](../pictures/) | Photos and renders |

## Quick start

1. Assemble the PCB per KiCad/BOM (NodeMCU-32S, Waveform Click, ILI9341, op-amp, rotary switch, buttons, jacks).
2. Flash the sketch (libraries: Adafruit GFX, Adafruit ILI9341).
3. Print and assemble the enclosure (M3×16 countersunk screws).
4. Calibrate: open probes, trim RV1 for **Vpp = 2.00 V**, keep rotary switch and on-screen range matched.

## Safety

Test **unpowered** parts only. Discharge capacitors first. Never connect live / powered circuits.

## Versions

| Part | Status |
| --- | --- |
| PCB | rev 1.1 (2026/10) |
| Firmware | V1.1 (2026/12) |
| Enclosure | current STL set from `asa_enclosure.py` |
