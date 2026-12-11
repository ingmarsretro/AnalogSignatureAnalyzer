# Software — ASA_Tester (Firmware V1.1)

## Overview

Arduino sketch for **ESP32 Dev Module** (WROOM / NodeMCU-32S). It drives the sine stimulus (AD9833), samples voltage and current, plots the V/I signature on the ILI9341, and optionally serves the same view via a **Wi-Fi web page**.

| File | Role |
| --- | --- |
| [`ASA_Tester/ASA_Tester.ino`](ASA_Tester/ASA_Tester.ino) | Main sketch (FW V1.1, 2026/12) |
| [`ASA_Tester/asa_web_page.h`](ASA_Tester/asa_web_page.h) | Web UI HTML/JS (PROGMEM) |

## Requirements

**Board:** ESP32 Dev Module  

**Libraries** (Library Manager):

- Adafruit GFX Library  
- Adafruit ILI9341  

Also used from the ESP32 core: `WiFi`, `WebServer`, `Preferences`, `SPI`.

## Controls (device)

| Button | Function |
| --- | --- |
| F+ / F− | Frequency step (10 Hz … 10 kHz) |
| range | Cycle on-screen range (100R / 1k / 10k / 100k) — **turn SW1 to match** |
| hold | Freeze / release the trace |

**Setup menu:** hold RANGE and HOLD through the boot splash.  
Items include Amplitude, Fullscreen, Beam (colour/width), WiFi, Manual, Exit.  
Settings are stored in NVS (`Preferences`).

**Serial 115200:** `u` / `d` frequency, `r` range, `h` hold, `?` help;  
`ssid <name>` / `pass <pwd>` for station credentials.

## Functional description

### 1. Stimulus (DDS)

- AD9833 on **HSPI**, SPI mode **3** (separate from the display SPI).
- Amplitude via AD5227 (CS GPIO 16); default step ≈ 0.57 Vpp at the click, ≈ 2 Vpp after the gain stage.
- Frequencies: 10, 50, 100, 200, 500, 1000, 2000, 5000, 10000 Hz.

### 2. Sampling

- ADC1: GPIO 34 (VDUT), 35 (VDRV), 32 (VREF).
- Conversion uses `ADC_FS_VOLTS` (default 3.30 V — set to the measured 3.3 V rail if absolute ohms matter).
- X/Y as in the hardware docs; graticule edge ±1.00 V.
- Up to 600 raw samples; at most ~80 polygon corners drawn (constant draw cost).
- At higher frequencies a time shift between sequential ADC channels reduces resistor “ellipse” artefacts.

### 3. Signature analysis

`Signature` provides:

- Vpp, Ipp, Vrms, Irms, phase  
- Estimated R / C / L and classification (`kind`, e.g. resistive/capacitive/open)  
- Overload flag  

Right-hand panel: RUN/HOLD, frequency, SW1 range, readings, “unpowered only” reminder.

### 4. Display

- ILI9341 320×240, VSPI @ 27 MHz.  
- Grid, axes, trace (selectable beam colour/width), side panel, fullscreen option.  
- Splash with version string; boot hint for setup.

### 5. Wi-Fi / web

- Soft-AP default: SSID `ASA-Tester`, password `asa12345` (changeable).  
- Optional station mode with saved credentials.  
- HTTP server on port 80: page mirrors panel + XY plot (`asa_web_page.h`).  
- API handlers for status, trace and Wi-Fi control (`handleApi*` in the sketch).

### 6. Main flow

- `setup()`: pins, prefs, display, DDS, splash, optional setup, Wi-Fi.  
- `loop()`: buttons, sampling (unless hold), draw trace/panel, `wifiPoll()` / serve clients.

## Calibration (firmware view)

1. 100 Hz, display and SW1 on **1k**.  
2. Open: trim RV1 until Vpp ≈ 2.00 V and the line reaches left/right grid edges.  
3. Short → vertical line.  
4. Known 1 kΩ resistor → diagonal, R estimate near 1 kΩ.

## Limits

- Stimulus ≈ ±1 V peak around 1.65 V — many LEDs/zeners above 1 V look open.  
- ESP32 ADC is noisy/non-linear; R/C/L are estimates.  
- No true simultaneous U/I sample → useful band is roughly 10 Hz to a few kHz.
