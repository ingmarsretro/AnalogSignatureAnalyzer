# Software — ASA_Tester (Firmware V1.1)

## Überblick

Arduino-Sketch für **ESP32 Dev Module** (WROOM / NodeMCU-32S). Erzeugt die Sinusanregung (AD9833), tastet Spannung und Strom ab, zeichnet die V/I-Signatur auf dem ILI9341 und stellt optional dieselbe Darstellung per **WLAN-Webseite** bereit.

| Datei | Rolle |
| --- | --- |
| [`ASA_Tester/ASA_Tester.ino`](ASA_Tester/ASA_Tester.ino) | Hauptsketch (FW V1.1, 2026/12) |
| [`ASA_Tester/asa_web_page.h`](ASA_Tester/asa_web_page.h) | HTML/JS der Web-UI (PROGMEM) |

## Voraussetzungen

**Board:** ESP32 Dev Module  

**Bibliotheken** (Library Manager):

- Adafruit GFX Library  
- Adafruit ILI9341  

Weitere genutzte ESP32-Core-Module: `WiFi`, `WebServer`, `Preferences`, `SPI`.

## Bedienung (Gerät)

| Taste | Funktion |
| --- | --- |
| F+ / F− | Frequenzschritt (10 Hz … 10 kHz) |
| range | Anzeige-Messbereich umschalten (100R / 1k / 10k / 100k) — **SW1 physisch mitdrehen** |
| hold | Spur einfrieren / freigeben |

**Setup-Menü:** RANGE und HOLD während des Boot-Splashs gedrückt halten.  
Einträge u. a.: Amplitude, Fullscreen, Beam (Farbe/Dicke), WiFi, Manual, Exit.  
Einstellungen werden in NVS (`Preferences`) gespeichert.

**Serial 115200:** `u` / `d` Frequenz, `r` Range, `h` Hold, `?` Hilfe;  
`ssid <name>` / `pass <pwd>` für Station-Credentials.

## Funktionsbeschreibung

### 1. Anregung (DDS)

- AD9833 auf **HSPI**, SPI-Mode **3** (separat vom Display-SPI).
- Amplitude über AD5227 (CS GPIO 16); Standardstufe ≈ 0,57 Vpp am Click, nach Verstärkung ≈ 2 Vpp am DUT-Pfad.
- Frequenzen: 10, 50, 100, 200, 500, 1000, 2000, 5000, 10000 Hz.

### 2. Abtastung

- ADC1: GPIO 34 (VDUT), 35 (VDRV), 32 (VREF).
- Umrechnung mit `ADC_FS_VOLTS` (Standard 3,30 V — bei Bedarf auf gemessene 3,3-V-Schiene setzen).
- X/Y-Berechnung wie in der Hardwaredoku; Rasterkante ±1,00 V.
- Bis zu 600 Rohsamples, gezeichnet maximal ~80 Polygonecken (konstante Zeichenlast).
- Bei höheren Frequenzen Zeitkorrektur zwischen sequentiellen ADC-Kanälen, um Ellipsen-Artefakte bei Widerständen zu verringern.

### 3. Signaturauswertung

Struktur `Signature` liefert u. a.:

- Vpp, Ipp, Vrms, Irms, Phase  
- Schätzwerte R / C / L und Klassifikation (`kind`, z. B. resistiv/kapazitiv/offen)  
- Overload-Erkennung  

Anzeige rechts: Status RUN/HOLD, Frequenz, SW1-Range, Messwerte, Hinweis „unpowered only“.

### 4. Display

- ILI9341 320×240, VSPI @ 27 MHz.  
- Gitter, Achsen, Spur (wählbare Beam-Farbe/-breite), Seitenpanel, Fullscreen-Option.  
- Splash mit Versionsstring; Boot-Hinweis für Setup.

### 5. WLAN / Web

- Soft-AP Standard: SSID `ASA-Tester`, Passwort `asa12345` (änderbar).  
- Optional Station-Modus mit gespeicherten Credentials.  
- HTTP-Server Port 80: Seite spiegelt Panel + XY-Plot (`asa_web_page.h`).  
- API-Endpunkte für Status, Trace und WiFi-Steuerung (siehe Sketch: `handleApi*`).

### 6. Hauptablauf

- `setup()`: Pins, Prefs, Display, DDS, Splash, optional Setup, WiFi.  
- `loop()`: Tasten, Sampling (wenn nicht Hold), Spur zeichnen, Panel aktualisieren, `wifiPoll()` / Web-Client bedienen.

## Kalibrierung (Firmware-Sicht)

1. 100 Hz, Display und SW1 auf **1k**.  
2. Offen: RV1 bis Vpp ≈ 2,00 V und Spur berührt linke/rechte Gitterkante.  
3. Kurzschluss → senkrechte Linie.  
4. Bekannter 1-kΩ-Widerstand → Diagonale, R-Schätzung nahe 1 kΩ.

## Grenzen

- Stimulus ≈ ±1 V Peak um 1,65 V — viele LEDs/Zener > 1 V wirken „offen“.  
- ESP32-ADC ist verrauscht/nicht linear; R/C/L sind Schätzungen.  
- Keine echte simultane Abtastung von U und I → sinnvoller Frequenzbereich eher 10 Hz bis wenige kHz.
