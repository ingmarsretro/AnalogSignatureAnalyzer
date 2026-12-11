/*
  ASA_Tester.ino
  Analogue Signature Analyzer for ESP32 (Arduino IDE)

  Stimulus:  AD9833 sine, amplified to 2 Vpp around a 1.65 V offset
  Sense:     voltage across the part  -> X
             current through Rsense   -> Y
  Display:   ILI9341 320x240 SPI, XY graticule

  Board:     ESP32 Dev Module (WROOM; avoid pins used by WROVER PSRAM)
  Libraries: Adafruit GFX, Adafruit ILI9341
             WiFi + WebServer (ESP32 core)

  AD9833 is on HSPI so it does not share the display SPI bus. SCLK idles high
  and the chip samples SDATA on the falling edge. On the ESP32 that is SPI mode 3
  (the core's mode 2 changes the data on that same edge, so the write is lost
  and the DDS stays in reset).
  Match the on-screen range to rotary switch SW1. The black probe is the 1.65 V
  virtual ground, not 0 V. Test unpowered parts only.

  ---------------------------------------------------------------------------
  Wiring
  ---------------------------------------------------------------------------
  Waveform click (AD9833 + AD5227, HSPI mode 3)
    SDI   GPIO 13   data into the AD9833
    SCK   GPIO 14   SPI clock. The click has no FCK pin.
    FSN   GPIO 21   AD9833 frame sync. This is the RST position
                    on the mikroBUS header, not the CS pin.
    CS    GPIO 16   AD5227 amplitude pot. Held high while the
                    AD9833 is written, or the pot mutes the SMA output.
                    Startup applies the saved amplitude.
                    Default is step 12, about 0.57 Vpp.
    3V3   3.3 V     do not use the DevKit 5 V pin
    GND   GND
    OEN   leave open (pulled up, 25 MHz clock stays on)
    Output is the SMA jack.

  ILI9341 (hardware VSPI, ESP32 defaults)
    SCK   GPIO 18
    MOSI  GPIO 23
    MISO  GPIO 19
    CS    GPIO 5
    DC    GPIO 22
    RST   GPIO 4
    LED   3.3 V through 100 ohm
    VCC   3.3 V

  ADC (ADC1 only, 0..3.3 V, 11 dB / ~12 dB attenuation)
    GPIO 34  VDUT   voltage at the red probe, after 1k + clamp
    GPIO 35  VDRV   drive side of the range resistor, after 1k + clamp
    GPIO 32  VREF   buffered 1.65 V offset

  Buttons to GND, internal pull-ups
    GPIO 25  frequency up     (setup: move up)
    GPIO 26  frequency down   (setup: move down)
    GPIO 27  range            (setup: enter)
    GPIO 33  hold / run
    Hold RANGE and HOLD through the boot splash to open setup.
    SETUP includes Amplitude, Fullscreen, Beam, WiFi, Manual, Exit.

  Serial 115200: u/d frequency, r range, h hold, ? help
             ssid <name> / pass <pwd> set station credentials
*/

#include <SPI.h>
#include <Preferences.h>
#include <WiFi.h>
#include <WebServer.h>
#include <Adafruit_GFX.h>
#include <Adafruit_ILI9341.h>
#include "asa_web_page.h"

static const char *FW_VERSION = "V1.1";
static const char *FW_DATE    = "2026/12";
static const char *AP_SSID_DEFAULT = "ASA-Tester";
static const char *AP_PASS_DEFAULT = "asa12345";

// ----- pins ---------------------------------------------------------------
static const uint8_t PIN_DDS_DATA  = 13; // Waveform click SDI
static const uint8_t PIN_DDS_CLK   = 14; // Waveform click SCK
static const uint8_t PIN_DDS_FSYNC = 21; // Waveform click FSN
static const uint8_t PIN_POT_CS    = 16; // Waveform click CS (AD5227)
// HSPI has no MISO. Parking it on VP (GPIO 36) keeps the bus off GPIO 12,
// which is the flash-voltage strapping pin.
static const int8_t PIN_DDS_MISO = 36;

static const uint8_t PIN_TFT_CS  = 5;
static const uint8_t PIN_TFT_DC  = 22;
static const uint8_t PIN_TFT_RST = 4;

static const uint8_t PIN_V_DUT = 34;
static const uint8_t PIN_V_DRV = 35;
static const uint8_t PIN_V_REF = 32;

static const uint8_t PIN_BTN_UP    = 25;
static const uint8_t PIN_BTN_DOWN  = 26;
static const uint8_t PIN_BTN_RANGE = 27;
static const uint8_t PIN_BTN_HOLD  = 33;

// Set this to the measured 3.3 V rail if absolute ohms are important.
// Signature shape does not depend on it; V and I scale together.
static const float ADC_FS_VOLTS = 3.30f;

// Graticule edge is +/- 1.00 V, which is exactly 2.00 Vpp open-circuit.
static const float VOLT_EDGE = 1.00f;

static const uint32_t DDS_MCLK_HZ = 25000000UL;
static const uint32_t TFT_SPI_HZ  = 27000000UL;

static const int MAX_SAMPLES = 600;
// The plot never needs more than this many corners. A 200 px graticule
// is smooth at 80, and the draw time stays the same at every frequency.
static const int DRAW_MAX = 80;

static const int SCREEN_W = 320;
static const int SCREEN_H = 240;
static int PLOT_X = 4;
static int PLOT_Y = 18;
static int PLOT_SIZE = 200;
static int PLOT_CX = PLOT_X + PLOT_SIZE / 2;
static int PLOT_CY = PLOT_Y + PLOT_SIZE / 2;
static const int PANEL_X = 210;

static const uint16_t COL_BG     = ILI9341_BLACK;
static const uint16_t COL_GRID   = 0x0320;
static const uint16_t COL_AXIS   = 0x0620;
static const uint16_t COL_CLIP   = 0xFFE0;
static const uint16_t COL_TEXT   = 0xC618;
static const uint16_t COL_HILITE = 0x07FF;
static const uint16_t COL_HOLD   = 0xFD20;
static const uint16_t COL_DIM    = 0x4A49;

// Jack full scale is the AD9833's 0.6 Vpp times the click gain
// of 1 + 40.2k/10k. Step 12 of 63 is 3.0 * 12/63 = 0.57 Vpp.
static const float DDS_FULL_VPP = 3.0f;
static const uint8_t AMP_STEP_DEFAULT = 12;

static const char *const BEAM_NAMES[] = {
  "Green", "Cyan", "Yellow", "White", "Orange", "Red"
};
static const uint16_t BEAM_COLORS[] = {
  0x07E0, 0x07FF, 0xFFE0, 0xFFFF, 0xFD20, 0xF800
};
static const int BEAM_COUNT = sizeof(BEAM_COLORS) / sizeof(BEAM_COLORS[0]);
static const uint8_t BEAM_WIDTH_MAX = 3;

struct Settings {
  uint8_t ampStep;
  bool fullScreen;
  uint8_t beamColor;
  uint8_t beamWidth;
  bool wifiEn;
  bool wifiAp;          // true = SoftAP, false = station
  char staSsid[33];
  char staPass[65];
};
static Settings gSet = {
  AMP_STEP_DEFAULT, false, 0, 1,
  false, true, "", ""
};
static Preferences gPrefs;
static WebServer gWeb(80);
static bool gWifiUp = false;
static char gWifiStatus[40] = "WiFi off";

// Last drawn XY samples for the browser (normalized -1..1).
static float gWebV[DRAW_MAX + 1];
static float gWebI[DRAW_MAX + 1];
static int gWebN = 0;

// ---------------------------------------------------------------------------
struct RangeDef {
  const char *label;
  float ohms;
};

static const RangeDef RANGES[] = {
  { "100R",  100.0f },
  { "1k",    1000.0f },
  { "10k",   10000.0f },
  { "100k",  100000.0f },
};
static const int RANGE_COUNT = sizeof(RANGES) / sizeof(RANGES[0]);

static const float FREQS_HZ[] = {
  10, 50, 100, 200, 500, 1000, 2000, 5000, 10000
};
static const int FREQ_COUNT = sizeof(FREQS_HZ) / sizeof(FREQS_HZ[0]);

struct Signature {
  float vpp;
  float ipp;
  float vrms;
  float irms;
  float phaseDeg;
  float rEst;
  float cEst;
  float lEst;
  bool overload;
  bool haveR;
  bool haveC;
  bool haveL;
  const char *kind;
  char detail[40];
};

struct Button {
  uint8_t pin;
  bool stableDown;
  bool lastRead;
  uint32_t lastChange;
  uint32_t lastRepeat;
  bool event;
};

enum MenuButton { MBTN_NONE, MBTN_UP, MBTN_DOWN, MBTN_RANGE };

// ---------------------------------------------------------------------------
Adafruit_ILI9341 tft(PIN_TFT_CS, PIN_TFT_DC, PIN_TFT_RST);
static SPIClass ddsSpi(HSPI);
//Adafruit_ILI9341 tft(PIN_TFT_CS, PIN_TFT_DC, 23, 18, PIN_TFT_RST, 19);

static float gV[MAX_SAMPLES];
static float gI[MAX_SAMPLES];
static int gN = 0;

static int gPrevX[MAX_SAMPLES];
static int gPrevY[MAX_SAMPLES];
static int gPrevN = 0;
static bool gPrevValid = false;
static bool gForceClear = true;

static int gFreqIndex = 2;   // 100 Hz
static int gRangeIndex = 1;  // 1k
static bool gHold = false;
static float gSampleRate = 8000.0f;
static Signature gSig;

static Button gBtnUp    = { PIN_BTN_UP,    false, false, 0, 0, false };
static Button gBtnDown  = { PIN_BTN_DOWN,  false, false, 0, 0, false };
static Button gBtnRange = { PIN_BTN_RANGE, false, false, 0, 0, false };
static Button gBtnHold  = { PIN_BTN_HOLD,  false, false, 0, 0, false };

// ---------------------------------------------------------------------------
static void setAdcAttenuation(uint8_t pin) {
#if defined(ADC_11db)
  analogSetPinAttenuation(pin, ADC_11db);
#elif defined(ADC_ATTEN_DB_12)
  analogSetPinAttenuation(pin, ADC_ATTEN_DB_12);
#else
  (void)pin;
  analogSetAttenuation(ADC_11db);
#endif
}

static float adcToVolts(int raw) {
  if (raw < 0) raw = 0;
  if (raw > 4095) raw = 4095;
  return (raw * ADC_FS_VOLTS) / 4095.0f;
}

static int readAdc(uint8_t pin) {
  analogRead(pin);             // discard the sample after a channel switch
  return analogRead(pin);
}

static float readVref() {
  long acc = 0;
  for (int i = 0; i < 16; i++) acc += readAdc(PIN_V_REF);
  return adcToVolts((int)(acc / 16));
}

static void formatHz(float hz, char *out, size_t n) {
  if (hz >= 1000.0f) snprintf(out, n, "%.2gkHz", hz / 1000.0f);
  else snprintf(out, n, "%.0fHz", hz);
}

static void formatOhms(float r, char *out, size_t n) {
  if (!(r > 0.0f) || r > 1.0e12f) {
    snprintf(out, n, "--");
    return;
  }
  if (r >= 1.0e6f) snprintf(out, n, "%.2fM", r / 1.0e6f);
  else if (r >= 1.0e3f) snprintf(out, n, "%.2fk", r / 1.0e3f);
  else snprintf(out, n, "%.1fR", r);
}

static void formatAmps(float a, char *out, size_t n) {
  float m = fabsf(a);
  if (m >= 1.0f) snprintf(out, n, "%.2fA", a);
  else if (m >= 1.0e-3f) snprintf(out, n, "%.2fmA", a * 1.0e3f);
  else if (m >= 1.0e-6f) snprintf(out, n, "%.1fuA", a * 1.0e6f);
  else snprintf(out, n, "%.0fnA", a * 1.0e9f);
}

static void formatFarads(float c, char *out, size_t n) {
  if (!(c > 0.0f)) {
    snprintf(out, n, "--");
    return;
  }
  if (c >= 1.0e-3f) snprintf(out, n, "%.2fmF", c * 1.0e3f);
  else if (c >= 1.0e-6f) snprintf(out, n, "%.2fuF", c * 1.0e6f);
  else if (c >= 1.0e-9f) snprintf(out, n, "%.1fnF", c * 1.0e9f);
  else snprintf(out, n, "%.0fpF", c * 1.0e12f);
}

static void formatHenries(float l, char *out, size_t n) {
  if (!(l > 0.0f)) {
    snprintf(out, n, "--");
    return;
  }
  if (l >= 1.0f) snprintf(out, n, "%.2fH", l);
  else if (l >= 1.0e-3f) snprintf(out, n, "%.2fmH", l * 1.0e3f);
  else snprintf(out, n, "%.1fuH", l * 1.0e6f);
}

// ---------------------------------------------------------------------------
static void pollButton(Button &b, bool repeat) {
  bool down = digitalRead(b.pin) == LOW;
  uint32_t now = millis();
  if (down != b.lastRead) {
    b.lastRead = down;
    b.lastChange = now;
  }
  if ((now - b.lastChange) < 25) return;
  if (down != b.stableDown) {
    b.stableDown = down;
    if (down) {
      b.event = true;
      b.lastRepeat = now;
    }
  } else if (repeat && down && (now - b.lastRepeat) > 180 && (now - b.lastChange) > 400) {
    b.event = true;
    b.lastRepeat = now;
  }
}

static bool takeEvent(Button &b) {
  bool e = b.event;
  b.event = false;
  return e;
}

// SCLK must already be high when FSYNC falls. Mode 3 on this core does that
// and changes SDATA on the rising edge, so the falling edge samples a stable bit.
static const SPISettings DDS_SPI(1000000, MSBFIRST, SPI_MODE3);

static void ddsWrite(uint16_t word) {
  digitalWrite(PIN_POT_CS, HIGH);
  ddsSpi.beginTransaction(DDS_SPI);
  delayMicroseconds(2);
  digitalWrite(PIN_DDS_FSYNC, LOW);
  delayMicroseconds(2);
  ddsSpi.transfer((uint8_t)(word >> 8));
  ddsSpi.transfer((uint8_t)(word & 0xFF));
  delayMicroseconds(2);
  digitalWrite(PIN_DDS_FSYNC, HIGH);
  ddsSpi.endTransaction();
}

// The click puts an AD5227 in front of the SMA jack. Each rising SCK while
// CS is low steps the wiper; SDI high steps toward full amplitude. The chip
// has no readback and does not wrap at the ends.
//
// Full scale at the jack is about 3.0 Vpp. gSet.ampStep selects the
// wiper: 3.0 * step/63. Default step 12 is 0.57 Vpp.
// LSB first keeps a short transferBits() on the low bits. Every bit is the
// same level, so the pot only sees a direction and one step per clock.
static const SPISettings POT_SPI(1000000, LSBFIRST, SPI_MODE3);

static void potClocks(bool up, uint8_t count) {
  while (count) {
    uint8_t n = count > 32 ? 32 : count;
    ddsSpi.transferBits(up ? 0xFFFFFFFFu : 0u, nullptr, n);
    count = (uint8_t)(count - n);
  }
}

static void potSet(uint8_t step) {
  if (step > 63) step = 63;
  digitalWrite(PIN_DDS_FSYNC, HIGH);
  digitalWrite(PIN_POT_CS, LOW);
  delayMicroseconds(2);
  ddsSpi.beginTransaction(POT_SPI);
  potClocks(false, 80); // run into the zero end stop from any position
  potClocks(true, step);
  ddsSpi.endTransaction();
  delayMicroseconds(2);
  digitalWrite(PIN_POT_CS, HIGH);
}

static void ddsApply() {
  float hz = FREQS_HZ[gFreqIndex];
  uint32_t fw = (uint32_t)((hz * 268435456.0f / (float)DDS_MCLK_HZ) + 0.5f);
  uint16_t lo = 0x4000 | (uint16_t)(fw & 0x3fff);
  uint16_t hi = 0x4000 | (uint16_t)((fw >> 14) & 0x3fff);

  ddsWrite(0x2100); // B28, reset
  ddsWrite(lo);     // FREQ0 LSBs
  ddsWrite(hi);     // FREQ0 MSBs
  ddsWrite(0xC000); // PHASE0 = 0
  ddsWrite(0x2000); // B28, sine, run
  ddsWrite(lo);     // program the tone again once the reset is cleared
  ddsWrite(hi);
}

static void ddsBegin() {
  pinMode(PIN_DDS_FSYNC, OUTPUT);
  pinMode(PIN_POT_CS, OUTPUT);
  digitalWrite(PIN_DDS_FSYNC, HIGH);
  digitalWrite(PIN_POT_CS, HIGH);
  ddsSpi.begin(PIN_DDS_CLK, PIN_DDS_MISO, PIN_DDS_DATA, -1);
  // FSYNC is still high, so this only parks SCLK in the idle-high state.
  ddsSpi.beginTransaction(DDS_SPI);
  ddsSpi.transfer(0);
  ddsSpi.endTransaction();
  delay(10);
  potSet(gSet.ampStep);
  ddsApply();
}

static void applyFrequency() {
  ddsApply();
  gForceClear = true;
}

static void pollSerial() {
  static char line[80];
  static uint8_t len = 0;

  while (Serial.available()) {
    char c = (char)Serial.read();
    if (c == '\r') continue;

    // Line mode for "ssid ..." / "pass ...". Single keys stay immediate.
    if (len > 0 || c == 's' || c == 'p') {
      if (c == '\n') {
        line[len] = 0;
        if (strncmp(line, "ssid ", 5) == 0) {
          strncpy(gSet.staSsid, line + 5, sizeof(gSet.staSsid) - 1);
          gSet.staSsid[sizeof(gSet.staSsid) - 1] = 0;
          saveSettings();
          Serial.print(F("SSID="));
          Serial.println(gSet.staSsid);
        } else if (strncmp(line, "pass ", 5) == 0) {
          strncpy(gSet.staPass, line + 5, sizeof(gSet.staPass) - 1);
          gSet.staPass[sizeof(gSet.staPass) - 1] = 0;
          saveSettings();
          Serial.println(F("password saved"));
        }
        len = 0;
      } else if (len + 1 < sizeof(line)) {
        line[len++] = c;
      }
      continue;
    }

    if (c == '\n') continue;
    if (c == 'u' || c == '+') {
      if (gFreqIndex < FREQ_COUNT - 1) gFreqIndex++;
      gHold = false;
      applyFrequency();
    } else if (c == 'd' || c == '-') {
      if (gFreqIndex > 0) gFreqIndex--;
      gHold = false;
      applyFrequency();
    } else if (c == 'r') {
      gRangeIndex = (gRangeIndex + 1) % RANGE_COUNT;
      gHold = false;
      gForceClear = true;
    } else if (c == 'h') {
      gHold = !gHold;
    } else if (c == '?') {
      Serial.println(F("u/d freq, r range, h hold"));
      Serial.println(F("ssid <name>"));
      Serial.println(F("pass <password>"));
    }
  }
}

static void handleButtons() {
  pollButton(gBtnUp, true);
  pollButton(gBtnDown, true);
  pollButton(gBtnRange, false);
  pollButton(gBtnHold, false);

  if (takeEvent(gBtnHold)) gHold = !gHold;

  if (gHold) {
    takeEvent(gBtnUp);
    takeEvent(gBtnDown);
    takeEvent(gBtnRange);
    return;
  }

  if (takeEvent(gBtnUp) && gFreqIndex < FREQ_COUNT - 1) {
    gFreqIndex++;
    applyFrequency();
  }
  if (takeEvent(gBtnDown) && gFreqIndex > 0) {
    gFreqIndex--;
    applyFrequency();
  }
  if (takeEvent(gBtnRange)) {
    gRangeIndex = (gRangeIndex + 1) % RANGE_COUNT;
    gForceClear = true;
  }
}

// ---------------------------------------------------------------------------
static void measureSampleRate() {
  const int n = 40;
  uint32_t t0 = micros();
  for (int i = 0; i < n; i++) {
    analogRead(PIN_V_DUT);
    analogRead(PIN_V_DUT);
    analogRead(PIN_V_DRV);
    analogRead(PIN_V_DRV);
  }
  uint32_t dt = micros() - t0;
  if (dt < 1) dt = 1;
  gSampleRate = (n * 1000000.0f) / (float)dt;
  Serial.print(F("Sample rate "));
  Serial.print(gSampleRate, 0);
  Serial.println(F(" Hz"));
}

static void capture() {
  float rangeOhms = RANGES[gRangeIndex].ohms;
  float hz = FREQS_HZ[gFreqIndex];
  // Two cycles are enough to measure the signature. The old floor of 160
  // samples kept adding extra cycles at 200 Hz and above, and every one of
  // those samples was drawn as its own line.
  int n = (int)((gSampleRate * 2.0f) / hz + 0.5f);
  if (n < 32) n = 32;
  if (n > MAX_SAMPLES) n = MAX_SAMPLES;

  float vRef = readVref();

  // frac = delay(V->I) / delay(V->next V). Used to shift the drive sample
  // back onto the voltage sample so a resistor stays a line, not an ellipse.
  uint32_t accNum = 0;
  uint32_t accDen = 0;

  for (int i = 0; i < n; i++) {
    uint32_t t0 = micros();
    int rawV = readAdc(PIN_V_DUT);
    uint32_t t1 = micros();
    int rawD = readAdc(PIN_V_DRV);
    uint32_t t2 = micros();
    uint32_t den = t2 - t0;
    if (den == 0) den = 1;
    accNum += (t1 - t0);
    accDen += den;

    gV[i] = adcToVolts(rawV) - vRef;
    // Temporary: store drive voltage relative to Vref. Current is computed
    // after alignment.
    gI[i] = adcToVolts(rawD) - vRef;

    if ((i & 31) == 0) yield();
  }

  float frac = (accDen > 0) ? ((float)accNum / (float)accDen) : 0.5f;
  if (frac < 0.05f) frac = 0.05f;
  if (frac > 0.95f) frac = 0.95f;

  // gI currently holds Vdrv. Align it to the Vdut timestamp, then I = dV/R.
  // Sample 0 has no previous drive reading, so it cannot be shifted. Drawing
  // it left a spur off the start of the curve, longer at higher frequencies.
  float prevDrv = gI[0];
  for (int i = 1; i < n; i++) {
    float drv = gI[i];
    float drvAligned = drv - frac * (drv - prevDrv);
    prevDrv = drv;
    gV[i - 1] = gV[i];
    gI[i - 1] = (drvAligned - gV[i]) / rangeOhms;
  }
  gN = n - 1;
}

static void analyse() {
  Signature s;
  memset(&s, 0, sizeof(s));
  s.kind = "No signal";
  s.detail[0] = 0;
  s.rEst = 0;
  s.cEst = 0;
  s.lEst = 0;

  if (gN < 8) {
    gSig = s;
    return;
  }

  double sumV = 0, sumI = 0;
  for (int i = 0; i < gN; i++) {
    sumV += gV[i];
    sumI += gI[i];
  }
  float meanV = (float)(sumV / gN);
  float meanI = (float)(sumI / gN);

  float vmin = 1e9f, vmax = -1e9f, imin = 1e9f, imax = -1e9f;
  double sumVV = 0, sumII = 0, sumVI = 0;
  double sumPos = 0, sumNeg = 0;
  double sumLead = 0;

  for (int i = 0; i < gN; i++) {
    float v = gV[i] - meanV;
    float ip = gI[i] - meanI;
    gV[i] = v;
    gI[i] = ip;
    if (v < vmin) vmin = v;
    if (v > vmax) vmax = v;
    if (ip < imin) imin = ip;
    if (ip > imax) imax = ip;
    sumVV += (double)v * v;
    sumII += (double)ip * ip;
    sumVI += (double)v * ip;
    if (ip >= 0) sumPos += ip;
    else sumNeg += -ip;
    if (i > 0) sumLead += (double)ip * (gV[i] - gV[i - 1]);
  }

  s.vpp = vmax - vmin;
  s.ipp = imax - imin;
  s.vrms = (float)sqrt(sumVV / gN);
  s.irms = (float)sqrt(sumII / gN);

  float denom = s.vrms * s.irms;
  float corr = 0;
  if (denom > 1e-12f) corr = (float)((sumVI / gN) / denom);
  if (corr > 1) corr = 1;
  if (corr < -1) corr = -1;
  float phase = acosf(corr) * 57.29578f;
  if (sumLead < 0) phase = -phase;
  s.phaseDeg = phase;

  float iEdge = VOLT_EDGE / RANGES[gRangeIndex].ohms;
  s.overload = (s.vpp > 1.90f) || (s.ipp > 1.90f * iEdge);

  bool vBig = s.vpp > 0.25f;
  bool iBig = s.ipp > (0.12f * 2.0f * iEdge);
  bool vSmall = s.vpp < 0.12f;
  bool iSmall = s.ipp < (0.08f * 2.0f * iEdge);
  float asymDen = (float)(sumPos + sumNeg);
  float asym = (asymDen > 1e-15) ? (float)((sumPos - sumNeg) / asymDen) : 0;

  if (!vBig && !iBig) {
    s.kind = "No signal";
    snprintf(s.detail, sizeof(s.detail), "check DDS / probes");
  } else if (vSmall && iBig) {
    s.kind = "Short";
    snprintf(s.detail, sizeof(s.detail), "V near 0");
  } else if (iSmall && vBig) {
    s.kind = "Open";
    snprintf(s.detail, sizeof(s.detail), "trim RV1 to 2Vpp");
  } else if (fabsf(asym) > 0.45f && iBig) {
    s.kind = "Diode";
    snprintf(s.detail, sizeof(s.detail), "anode at %s", (asym > 0) ? "RED" : "BLK");
  } else if (fabsf(corr) >= 0.90f && s.irms > 0) {
    s.kind = "Resistor";
    s.haveR = true;
    s.rEst = s.vrms / s.irms;
    char buf[16];
    formatOhms(s.rEst, buf, sizeof(buf));
    snprintf(s.detail, sizeof(s.detail), "R %s", buf);
  } else if (fabsf(phase) >= 50.0f && vBig && iBig && s.irms > 0) {
    float z = s.vrms / s.irms;
    if (phase > 0) {
      s.kind = "Capacitive";
      s.haveC = true;
      float xc = z;
      s.cEst = 1.0f / (2.0f * 3.1415926f * FREQS_HZ[gFreqIndex] * xc);
      char buf[16];
      formatFarads(s.cEst, buf, sizeof(buf));
      snprintf(s.detail, sizeof(s.detail), "C~%s", buf);
    } else {
      s.kind = "Inductive";
      s.haveL = true;
      s.lEst = z / (2.0f * 3.1415926f * FREQS_HZ[gFreqIndex]);
      char buf[16];
      formatHenries(s.lEst, buf, sizeof(buf));
      snprintf(s.detail, sizeof(s.detail), "L~%s", buf);
    }
  } else if (iBig && vBig && fabsf(asym) > 0.25f) {
    s.kind = "Nonlinear";
    snprintf(s.detail, sizeof(s.detail), "junction / zener");
  } else {
    s.kind = "Complex";
    snprintf(s.detail, sizeof(s.detail), "ph %+.0f deg", s.phaseDeg);
  }

  gSig = s;
}

// ---------------------------------------------------------------------------
static int mapX(float volts) {
  float n = volts / VOLT_EDGE;
  if (n > 1) n = 1;
  if (n < -1) n = -1;
  return PLOT_CX + (int)(n * (PLOT_SIZE / 2 - 3));
}

static int mapY(float amps) {
  float edge = VOLT_EDGE / RANGES[gRangeIndex].ohms;
  float n = amps / edge;
  if (n > 1) n = 1;
  if (n < -1) n = -1;
  return PLOT_CY - (int)(n * (PLOT_SIZE / 2 - 3));
}

static bool clipped(float volts, float amps) {
  float iEdge = VOLT_EDGE / RANGES[gRangeIndex].ohms;
  return fabsf(volts) >= 0.98f * VOLT_EDGE || fabsf(amps) >= 0.98f * iEdge;
}

static void drawGrid() {
  tft.drawRect(PLOT_X, PLOT_Y, PLOT_SIZE, PLOT_SIZE, COL_AXIS);
  for (int d = 1; d <= 3; d++) {
    int o = (PLOT_SIZE * d) / 8;
    int x0 = PLOT_CX - o;
    int x1 = PLOT_CX + o;
    int y0 = PLOT_CY - o;
    int y1 = PLOT_CY + o;
    tft.drawFastVLine(x0, PLOT_Y + 1, PLOT_SIZE - 2, COL_GRID);
    tft.drawFastVLine(x1, PLOT_Y + 1, PLOT_SIZE - 2, COL_GRID);
    tft.drawFastHLine(PLOT_X + 1, y0, PLOT_SIZE - 2, COL_GRID);
    tft.drawFastHLine(PLOT_X + 1, y1, PLOT_SIZE - 2, COL_GRID);
  }
  tft.drawFastVLine(PLOT_CX, PLOT_Y + 1, PLOT_SIZE - 2, COL_AXIS);
  tft.drawFastHLine(PLOT_X + 1, PLOT_CY, PLOT_SIZE - 2, COL_AXIS);
}

static void applyLayout() {
  if (gSet.fullScreen) {
    PLOT_SIZE = 236;
    PLOT_X = (SCREEN_W - PLOT_SIZE) / 2;
    PLOT_Y = (SCREEN_H - PLOT_SIZE) / 2;
  } else {
    PLOT_SIZE = 200;
    PLOT_X = 4;
    PLOT_Y = 18;
  }
  PLOT_CX = PLOT_X + PLOT_SIZE / 2;
  PLOT_CY = PLOT_Y + PLOT_SIZE / 2;
}

static uint16_t beamColor() {
  uint8_t i = gSet.beamColor;
  if (i >= BEAM_COUNT) i = 0;
  return BEAM_COLORS[i];
}

static uint16_t clipColor() {
  return (beamColor() == COL_CLIP) ? ILI9341_RED : COL_CLIP;
}

// Width is a pixel count. The grid is redrawn after the erase, so a thicker
// beam does not change the graticule color or spacing.
static void strokeLine(int x0, int y0, int x1, int y1, uint16_t color) {
  uint8_t width = gSet.beamWidth;
  if (width < 1) width = 1;
  if (width > BEAM_WIDTH_MAX) width = BEAM_WIDTH_MAX;
  tft.drawLine(x0, y0, x1, y1, color);
  if (width >= 2) {
    tft.drawLine(x0 + 1, y0, x1 + 1, y1, color);
    tft.drawLine(x0, y0 + 1, x1, y1 + 1, color);
  }
  if (width >= 3) {
    tft.drawLine(x0 - 1, y0, x1 - 1, y1, color);
    tft.drawLine(x0, y0 - 1, x1, y1 - 1, color);
  }
}

static void eraseTrace() {
  if (!gPrevValid || gPrevN < 2) return;
  for (int i = 1; i < gPrevN; i++) {
    strokeLine(gPrevX[i - 1], gPrevY[i - 1], gPrevX[i], gPrevY[i], COL_BG);
  }
}

static void fillWebTrace(const int *idx, int pts, float iEdge) {
  if (iEdge < 1e-15f) iEdge = 1e-15f;
  for (int p = 0; p < pts; p++) {
    int i = idx[p];
    float vn = gV[i] / VOLT_EDGE;
    float in = gI[i] / iEdge;
    if (vn > 1) vn = 1;
    if (vn < -1) vn = -1;
    if (in > 1) in = 1;
    if (in < -1) in = -1;
    gWebV[p] = vn;
    gWebI[p] = in;
  }
  gWebN = pts;
}

static void drawTrace() {
  if (gN < 2) return;

  // One cycle, thinned to DRAW_MAX corners. Above 200 Hz a cycle is only a
  // handful of ADC samples, so drawing every captured sample was a run of
  // long lines and the buttons were stuck behind that redraw.
  int span = (int)(gSampleRate / FREQS_HZ[gFreqIndex] + 0.5f);
  bool fullCycle = (span >= 4) && (span <= gN);
  int cycle = span;
  if (cycle < 2) cycle = gN;
  if (cycle > gN) cycle = gN;

  int pts = cycle;
  if (pts > DRAW_MAX) pts = DRAW_MAX;
  if (pts < 2) return;

  int idx[DRAW_MAX + 1];
  for (int p = 0; p < pts; p++) {
    int i = (int)(((int32_t)p * (cycle - 1) + (pts - 1) / 2) / (pts - 1));
    if (i >= gN) i = gN - 1;
    idx[p] = i;
    gPrevX[p] = mapX(gV[i]);
    gPrevY[p] = mapY(gI[i]);
  }
  int segs = pts;
  if (fullCycle) {
    idx[pts] = idx[0];
    gPrevX[pts] = gPrevX[0];
    gPrevY[pts] = gPrevY[0];
    segs = pts + 1;
  }

  fillWebTrace(idx, segs, VOLT_EDGE / RANGES[gRangeIndex].ohms);

  uint16_t col = beamColor();
  uint16_t over = clipColor();
  for (int p = 1; p < segs; p++) {
    uint16_t seg = col;
    if (!gHold && (clipped(gV[idx[p - 1]], gI[idx[p - 1]]) ||
                   clipped(gV[idx[p]], gI[idx[p]]))) {
      seg = over;
    }
    strokeLine(gPrevX[p - 1], gPrevY[p - 1], gPrevX[p], gPrevY[p], seg);
  }
  gPrevN = segs;
  gPrevValid = true;
}

static void invalidatePanel();

static void drawChrome() {
  applyLayout();
  tft.fillScreen(COL_BG);
  if (!gSet.fullScreen) {
    tft.fillRect(0, 0, SCREEN_W, 16, 0x1082);
    tft.setTextColor(COL_HILITE, 0x1082);
    tft.setTextSize(1);
    tft.setCursor(4, 4);
    tft.print(F("ASA"));
    tft.setTextColor(COL_TEXT, 0x1082);
    tft.setCursor(248, 4);
    tft.print(F("X=V  Y=I"));
    tft.setTextColor(COL_DIM, COL_BG);
    tft.setCursor(4, SCREEN_H - 10);
    tft.print(F("F+ F- RANGE HOLD"));
    tft.setCursor(168, SCREEN_H - 10);
    tft.print(F("unpowered only"));
  }
  gForceClear = true;
  gPrevValid = false;
  invalidatePanel();
}

static bool gPanelDrawn = false;
static int gShownFreq = -1;
static int gShownRange = -1;
static int gShownHold = -1;
static bool gShownOver = false;
static char gShownVpp[16];
static char gShownIpp[16];
static char gShownPhase[16];
static char gShownKind[20];
static char gShownDetail[24];
static char gShownDiv[16];
static uint32_t gShownMeasAt = 0;

static void invalidatePanel() {
  gPanelDrawn = false;
  gShownFreq = -1;
  gShownRange = -1;
  gShownHold = -1;
  gShownOver = false;
  gShownVpp[0] = 0;
  gShownIpp[0] = 0;
  gShownPhase[0] = 0;
  gShownKind[0] = 0;
  gShownDetail[0] = 0;
  gShownDiv[0] = 0;
  gShownMeasAt = 0;
}

// Reprint a fixed-width field over its own background. Skipping unchanged
// fields is what keeps the column from blanking on every sample.
static void printField(int x, int y, const char *text, uint16_t fg, int width) {
  tft.setTextColor(fg, COL_BG);
  tft.setCursor(x, y);
  int n = 0;
  while (text[n] != 0 && n < width) {
    tft.write((uint8_t)text[n]);
    n++;
  }
  while (n < width) {
    tft.write(' ');
    n++;
  }
}

static bool fieldChanged(char *prev, size_t prevLen, const char *next) {
  if (strcmp(prev, next) == 0) return false;
  strncpy(prev, next, prevLen - 1);
  prev[prevLen - 1] = 0;
  return true;
}

static void drawPanel() {
  tft.setTextSize(1);

  if (!gPanelDrawn) {
    tft.setTextColor(COL_DIM, COL_BG);
    tft.setCursor(PANEL_X, PLOT_Y + 48);
    tft.print(F("Vpp"));
    tft.setCursor(PANEL_X, PLOT_Y + 74);
    tft.print(F("Ipp"));
    tft.setCursor(PANEL_X, PLOT_Y + 100);
    tft.print(F("phase"));
    tft.setCursor(PANEL_X, PLOT_Y + 166);
    tft.print(F("0.25V/div"));
    gPanelDrawn = true;
  }

  int hold = gHold ? 1 : 0;
  if (hold != gShownHold) {
    gShownHold = hold;
    printField(PANEL_X, PLOT_Y + 2, gHold ? "HOLD" : "RUN",
               gHold ? COL_HOLD : COL_HILITE, 8);
  }

  if (gFreqIndex != gShownFreq) {
    gShownFreq = gFreqIndex;
    char buf[16];
    formatHz(FREQS_HZ[gFreqIndex], buf, sizeof(buf));
    printField(PANEL_X, PLOT_Y + 16, buf, ILI9341_WHITE, 10);
  }

  if (gRangeIndex != gShownRange) {
    gShownRange = gRangeIndex;
    char buf[24];
    snprintf(buf, sizeof(buf), "SW1 %s", RANGES[gRangeIndex].label);
    printField(PANEL_X, PLOT_Y + 30, buf, ILI9341_WHITE, 10);

    float iDiv = 0.25f / RANGES[gRangeIndex].ohms;
    char amps[16];
    formatAmps(iDiv, amps, sizeof(amps));
    snprintf(buf, sizeof(buf), "%s/div", amps);
    if (fieldChanged(gShownDiv, sizeof(gShownDiv), buf)) {
      printField(PANEL_X, PLOT_Y + 178, buf, COL_DIM, 12);
    }
  }

  uint32_t now = millis();
  if (gShownMeasAt != 0 && (now - gShownMeasAt) < 250) return;
  gShownMeasAt = now;

  char buf[24];
  snprintf(buf, sizeof(buf), "%.2fV", gSig.vpp);
  if (fieldChanged(gShownVpp, sizeof(gShownVpp), buf)) {
    printField(PANEL_X, PLOT_Y + 58, buf, ILI9341_WHITE, 10);
  }

  formatAmps(gSig.ipp, buf, sizeof(buf));
  if (fieldChanged(gShownIpp, sizeof(gShownIpp), buf)) {
    printField(PANEL_X, PLOT_Y + 84, buf, ILI9341_WHITE, 10);
  }

  snprintf(buf, sizeof(buf), "%+.0f deg", gSig.phaseDeg);
  if (fieldChanged(gShownPhase, sizeof(gShownPhase), buf)) {
    printField(PANEL_X, PLOT_Y + 110, buf, ILI9341_WHITE, 10);
  }

  bool kindChanged = fieldChanged(gShownKind, sizeof(gShownKind), gSig.kind ? gSig.kind : "");
  if (kindChanged || gSig.overload != gShownOver) {
    printField(PANEL_X, PLOT_Y + 130, gShownKind,
               gSig.overload ? COL_CLIP : COL_HILITE, 12);
  }

  if (fieldChanged(gShownDetail, sizeof(gShownDetail), gSig.detail)) {
    printField(PANEL_X, PLOT_Y + 144, gShownDetail, ILI9341_WHITE, 18);
  }

  if (gSig.overload != gShownOver) {
    gShownOver = gSig.overload;
    printField(PANEL_X, PLOT_Y + 192, gSig.overload ? "OVERLOAD" : "",
               COL_CLIP, 8);
  }
}

static void drawPlot() {
  // Do not wrap these in startWrite(). fillRect, drawLine and drawFast*
  // each take the SPI lock themselves. On ESP32 that lock is not re-entrant,
  // so an outer startWrite() deadlocks on the first line and the panel never
  // gets drawn. The screen then stays on the setup chrome forever.
  if (!gSet.fullScreen) drawPanel();
  if (gForceClear) {
    tft.fillRect(PLOT_X, PLOT_Y, PLOT_SIZE, PLOT_SIZE, COL_BG);
    gPrevValid = false;
    gForceClear = false;
  } else {
    eraseTrace();
  }
  drawGrid();
  drawTrace();
}

static void drawHoldBadge(bool on) {
  if (!gSet.fullScreen) return;
  tft.setTextSize(1);
  tft.setTextColor(on ? COL_HOLD : COL_BG, COL_BG);
  tft.setCursor(4, 4);
  tft.print(F("HOLD"));
}

static void logSerial() {
  static uint32_t last = 0;
  if (millis() - last < 500) return;
  last = millis();
  Serial.print(FREQS_HZ[gFreqIndex], 0);
  Serial.print(F(" Hz  SW1="));
  Serial.print(RANGES[gRangeIndex].label);
  Serial.print(F("  "));
  Serial.print(gSig.kind);
  Serial.print(F("  "));
  Serial.print(gSig.detail);
  Serial.print(F("  Vpp="));
  Serial.print(gSig.vpp, 3);
  Serial.print(F(" Ipp="));
  Serial.println(gSig.ipp, 6);
}

// ---------------------------------------------------------------------------
static void clampSettings() {
  if (gSet.ampStep > 63) gSet.ampStep = AMP_STEP_DEFAULT;
  if (gSet.beamColor >= BEAM_COUNT) gSet.beamColor = 0;
  if (gSet.beamWidth < 1 || gSet.beamWidth > BEAM_WIDTH_MAX) gSet.beamWidth = 1;
  gSet.staSsid[sizeof(gSet.staSsid) - 1] = 0;
  gSet.staPass[sizeof(gSet.staPass) - 1] = 0;
}

static void loadSettings() {
  gPrefs.begin("asa", true);
  gSet.ampStep = gPrefs.getUChar("amp", AMP_STEP_DEFAULT);
  gSet.fullScreen = gPrefs.getBool("full", false);
  gSet.beamColor = gPrefs.getUChar("col", 0);
  gSet.beamWidth = gPrefs.getUChar("wid", 1);
  gSet.wifiEn = gPrefs.getBool("wifien", false);
  gSet.wifiAp = gPrefs.getBool("wifiap", true);
  String ss = gPrefs.getString("ssid", "");
  String pw = gPrefs.getString("pass", "");
  gPrefs.end();
  strncpy(gSet.staSsid, ss.c_str(), sizeof(gSet.staSsid) - 1);
  strncpy(gSet.staPass, pw.c_str(), sizeof(gSet.staPass) - 1);
  gSet.staSsid[sizeof(gSet.staSsid) - 1] = 0;
  gSet.staPass[sizeof(gSet.staPass) - 1] = 0;
  clampSettings();
}

static void saveSettings() {
  clampSettings();
  gPrefs.begin("asa", false);
  gPrefs.putUChar("amp", gSet.ampStep);
  gPrefs.putBool("full", gSet.fullScreen);
  gPrefs.putUChar("col", gSet.beamColor);
  gPrefs.putUChar("wid", gSet.beamWidth);
  gPrefs.putBool("wifien", gSet.wifiEn);
  gPrefs.putBool("wifiap", gSet.wifiAp);
  gPrefs.putString("ssid", gSet.staSsid);
  gPrefs.putString("pass", gSet.staPass);
  gPrefs.end();
}

static void formatAmp(char *out, size_t n, uint8_t step) {
  float v = DDS_FULL_VPP * (float)step / 63.0f;
  snprintf(out, n, "%.2fV", v);
}

static void drawCentered(int y, const char *text, uint8_t size, uint16_t fg) {
  tft.setTextSize(size);
  tft.setTextColor(fg, COL_BG);
  int w = (int)strlen(text) * 6 * (int)size;
  int x = (SCREEN_W - w) / 2;
  if (x < 0) x = 0;
  tft.setCursor(x, y);
  tft.print(text);
}

static void drawSplash() {
  tft.fillScreen(COL_BG);
  drawCentered(68, "ASA", 3, COL_HILITE);
  drawCentered(108, "ASA - Analogsignature Component Tester", 1, ILI9341_WHITE);
  char fw[28];
  snprintf(fw, sizeof(fw), "FW. %s  %s", FW_VERSION, FW_DATE);
  drawCentered(132, fw, 1, COL_TEXT);
  drawCentered(150, "by ingmarsretro", 1, COL_TEXT);
}

static void drawBootHint() {
  tft.fillScreen(COL_BG);
  drawCentered(96, "press hold+range", 2, COL_HILITE);
  drawCentered(126, "while boot for setup", 2, COL_TEXT);
}

static void syncButton(Button &b) {
  b.lastRead = digitalRead(b.pin) == LOW;
  b.stableDown = b.lastRead;
  b.lastChange = millis();
  b.lastRepeat = millis();
  b.event = false;
}

static void syncAllButtons() {
  syncButton(gBtnUp);
  syncButton(gBtnDown);
  syncButton(gBtnRange);
  syncButton(gBtnHold);
}

// True when RANGE and HOLD are still down at the end of the splash.
static bool awaitSetupChord(uint32_t t0, uint32_t durationMs) {
  while ((millis() - t0) < durationMs) delay(10);
  uint32_t t = millis();
  while ((millis() - t) < 40) {
    if (digitalRead(PIN_BTN_RANGE) != LOW || digitalRead(PIN_BTN_HOLD) != LOW) return false;
    delay(5);
  }
  return true;
}

static MenuButton pollMenuButton() {
  pollButton(gBtnUp, true);
  pollButton(gBtnDown, true);
  pollButton(gBtnRange, false);
  pollButton(gBtnHold, false);
  takeEvent(gBtnHold);
  if (takeEvent(gBtnUp)) return MBTN_UP;
  if (takeEvent(gBtnDown)) return MBTN_DOWN;
  if (takeEvent(gBtnRange)) return MBTN_RANGE;
  return MBTN_NONE;
}

// ---------------------------------------------------------------------------
static String jsonEscape(const char *s) {
  String o;
  if (!s) return o;
  while (*s) {
    char c = *s++;
    if (c == '"' || c == '\\') { o += '\\'; o += c; }
    else if ((uint8_t)c < 0x20) o += ' ';
    else o += c;
  }
  return o;
}

static String wifiIpString() {
  if (!gWifiUp) return String("-");
  if (gSet.wifiAp) return WiFi.softAPIP().toString();
  return WiFi.localIP().toString();
}

static const char *wifiModeLabel() {
  if (!gSet.wifiEn) return "off";
  if (!gWifiUp) return gSet.wifiAp ? "AP.." : "STA..";
  return gSet.wifiAp ? "AP" : "STA";
}

static void handleRoot() {
  gWeb.send_P(200, "text/html", WEB_PAGE);
}

static void handleApiStatus() {
  char freq[16], ipp[16], phase[16], amp[12];
  formatHz(FREQS_HZ[gFreqIndex], freq, sizeof(freq));
  formatAmps(gSig.ipp, ipp, sizeof(ipp));
  snprintf(phase, sizeof(phase), "%+.0f deg", gSig.phaseDeg);
  formatAmp(amp, sizeof(amp), gSet.ampStep);

  String json = "{";
  json += "\"fw\":\""; json += FW_VERSION; json += " "; json += FW_DATE; json += "\",";
  json += "\"hold\":"; json += gHold ? "true" : "false"; json += ",";
  json += "\"freq\":\""; json += freq; json += "\",";
  json += "\"range\":\""; json += RANGES[gRangeIndex].label; json += "\",";
  json += "\"vpp\":\""; json += String(gSig.vpp, 2); json += "V\",";
  json += "\"ipp\":\""; json += ipp; json += "\",";
  json += "\"phase\":\""; json += phase; json += "\",";
  json += "\"kind\":\""; json += jsonEscape(gSig.kind ? gSig.kind : ""); json += "\",";
  json += "\"detail\":\""; json += jsonEscape(gSig.detail); json += "\",";
  json += "\"overload\":"; json += gSig.overload ? "true" : "false"; json += ",";
  json += "\"amp\":\""; json += amp; json += "\",";
  json += "\"wifiEn\":"; json += gSet.wifiEn ? "true" : "false"; json += ",";
  json += "\"wifiAp\":"; json += gSet.wifiAp ? "true" : "false"; json += ",";
  json += "\"wifiMode\":\""; json += wifiModeLabel(); json += "\",";
  json += "\"ip\":\""; json += wifiIpString(); json += "\",";
  json += "\"ssid\":\"";
  json += jsonEscape(gSet.wifiAp ? AP_SSID_DEFAULT : gSet.staSsid);
  json += "\",";
  json += "\"staSsid\":\""; json += jsonEscape(gSet.staSsid); json += "\"";
  json += "}";
  gWeb.send(200, "application/json", json);
}

static void handleApiTrace() {
  String json = "{\"color\":\"#";
  uint16_t c = beamColor();
  char hex[8];
  snprintf(hex, sizeof(hex), "%02X%02X%02X",
           ((c >> 11) & 0x1F) * 255 / 31,
           ((c >> 5) & 0x3F) * 255 / 63,
           (c & 0x1F) * 255 / 31);
  json += hex;
  json += "\",\"width\":";
  json += String(gSet.beamWidth);
  json += ",\"pts\":[";
  for (int i = 0; i < gWebN; i++) {
    if (i) json += ',';
    json += '[';
    json += String(gWebV[i], 4);
    json += ',';
    json += String(gWebI[i], 4);
    json += ']';
  }
  json += "]}";
  gWeb.send(200, "application/json", json);
}

static void wifiStop();
static void wifiStart();

static void handleApiWifi() {
  if (gWeb.hasArg("en")) gSet.wifiEn = gWeb.arg("en") != "0";
  if (gWeb.hasArg("mode")) gSet.wifiAp = gWeb.arg("mode") != "sta";
  if (gWeb.hasArg("ssid")) {
    strncpy(gSet.staSsid, gWeb.arg("ssid").c_str(), sizeof(gSet.staSsid) - 1);
    gSet.staSsid[sizeof(gSet.staSsid) - 1] = 0;
  }
  if (gWeb.hasArg("pass") && gWeb.arg("pass").length() > 0) {
    strncpy(gSet.staPass, gWeb.arg("pass").c_str(), sizeof(gSet.staPass) - 1);
    gSet.staPass[sizeof(gSet.staPass) - 1] = 0;
  }
  saveSettings();
  wifiStop();
  if (gSet.wifiEn) wifiStart();
  String msg = gSet.wifiEn ? ("WiFi " + String(wifiModeLabel()) + " " + wifiIpString())
                           : String("WiFi off");
  gWeb.send(200, "application/json", String("{\"ok\":true,\"msg\":\"") + msg + "\"}");
}

static void wifiStop() {
  gWeb.stop();
  WiFi.softAPdisconnect(true);
  WiFi.disconnect(true, true);
  WiFi.mode(WIFI_OFF);
  gWifiUp = false;
  snprintf(gWifiStatus, sizeof(gWifiStatus), "WiFi off");
}

static void wifiStart() {
  wifiStop();
  if (!gSet.wifiEn) return;

  if (gSet.wifiAp) {
    WiFi.mode(WIFI_AP);
    bool ok = WiFi.softAP(AP_SSID_DEFAULT, AP_PASS_DEFAULT);
    gWifiUp = ok;
    if (ok) {
      snprintf(gWifiStatus, sizeof(gWifiStatus), "AP %s",
               WiFi.softAPIP().toString().c_str());
    } else {
      snprintf(gWifiStatus, sizeof(gWifiStatus), "AP failed");
    }
  } else {
    if (gSet.staSsid[0] == 0) {
      snprintf(gWifiStatus, sizeof(gWifiStatus), "no STA SSID");
      return;
    }
    WiFi.mode(WIFI_STA);
    WiFi.begin(gSet.staSsid, gSet.staPass);
    snprintf(gWifiStatus, sizeof(gWifiStatus), "STA connecting");
    uint32_t t0 = millis();
    while (WiFi.status() != WL_CONNECTED && (millis() - t0) < 12000) {
      delay(200);
      yield();
    }
    gWifiUp = (WiFi.status() == WL_CONNECTED);
    if (gWifiUp) {
      snprintf(gWifiStatus, sizeof(gWifiStatus), "STA %s",
               WiFi.localIP().toString().c_str());
    } else {
      snprintf(gWifiStatus, sizeof(gWifiStatus), "STA failed");
      WiFi.disconnect(true, true);
      WiFi.mode(WIFI_OFF);
    }
  }

  if (gWifiUp) {
    gWeb.on("/", HTTP_GET, handleRoot);
    gWeb.on("/api/status", HTTP_GET, handleApiStatus);
    gWeb.on("/api/trace", HTTP_GET, handleApiTrace);
    gWeb.on("/api/wifi", HTTP_POST, handleApiWifi);
    gWeb.begin();
    Serial.print(F("Web http://"));
    Serial.println(wifiIpString());
  }
  Serial.println(gWifiStatus);
}

static void wifiPoll() {
  if (gWifiUp) gWeb.handleClient();
}

static const char TEXT_CHARS[] =
  " ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_.@";

static int charsetIndex(char c) {
  const char *p = strchr(TEXT_CHARS, c);
  if (!p) return 0;
  return (int)(p - TEXT_CHARS);
}

static void drawTextEditor(const char *title, const char *buf, size_t cursor, size_t maxLen) {
  tft.fillScreen(COL_BG);
  drawCentered(8, title, 2, COL_HILITE);
  tft.setTextSize(1);
  tft.setCursor(12, 48);
  for (size_t i = 0; buf[i]; i++) {
    if (i == cursor) tft.setTextColor(COL_BG, COL_HILITE);
    else tft.setTextColor(ILI9341_WHITE, COL_BG);
    tft.write((uint8_t)buf[i]);
  }
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(12, 80);
  tft.print(F("F+ F- change char"));
  tft.setCursor(12, 96);
  tft.print(F("RANGE next / append"));
  tft.setCursor(12, 112);
  tft.print(F("HOLD save and back"));
  tft.setCursor(12, 136);
  tft.print(F("Serial also: ssid / pass"));
  tft.setTextColor(COL_DIM, COL_BG);
  tft.setCursor(12, 214);
  char tip[40];
  snprintf(tip, sizeof(tip), "len %u / %u", (unsigned)strlen(buf), (unsigned)maxLen);
  tft.print(tip);
}

static void runTextEditor(const char *title, char *buf, size_t bufSize) {
  const int charCount = (int)(sizeof(TEXT_CHARS) - 1);
  size_t maxLen = bufSize - 1;
  if (strlen(buf) > maxLen) buf[maxLen] = 0;
  if (buf[0] == 0) {
    buf[0] = 'A';
    buf[1] = 0;
  }
  size_t cursor = strlen(buf) - 1;

  drawTextEditor(title, buf, cursor, maxLen);
  while (digitalRead(PIN_BTN_UP) == LOW || digitalRead(PIN_BTN_DOWN) == LOW ||
         digitalRead(PIN_BTN_RANGE) == LOW || digitalRead(PIN_BTN_HOLD) == LOW) {
    delay(10);
  }
  syncAllButtons();

  for (;;) {
    pollSerial();
    pollButton(gBtnUp, true);
    pollButton(gBtnDown, true);
    pollButton(gBtnRange, false);
    pollButton(gBtnHold, false);

    if (takeEvent(gBtnHold)) {
      size_t n = strlen(buf);
      while (n > 0 && buf[n - 1] == ' ') buf[--n] = 0;
      saveSettings();
      return;
    }
    if (takeEvent(gBtnUp)) {
      int idx = (charsetIndex(buf[cursor]) + 1) % charCount;
      buf[cursor] = TEXT_CHARS[idx];
      drawTextEditor(title, buf, cursor, maxLen);
    } else if (takeEvent(gBtnDown)) {
      int idx = (charsetIndex(buf[cursor]) + charCount - 1) % charCount;
      buf[cursor] = TEXT_CHARS[idx];
      drawTextEditor(title, buf, cursor, maxLen);
    } else if (takeEvent(gBtnRange)) {
      if (cursor + 1 < strlen(buf)) {
        cursor++;
      } else if (strlen(buf) < maxLen) {
        size_t n = strlen(buf);
        buf[n] = 'A';
        buf[n + 1] = 0;
        cursor = n;
      }
      drawTextEditor(title, buf, cursor, maxLen);
    } else {
      delay(5);
    }
  }
}

static const int WIFI_MENU_ITEMS = 6;

static void drawWifiMenu(int sel) {
  tft.fillScreen(COL_BG);
  tft.setTextSize(2);
  tft.setTextColor(COL_HILITE, COL_BG);
  tft.setCursor(16, 8);
  tft.print(F("WIFI"));

  const char *labels[WIFI_MENU_ITEMS] = {
    "Enable", "Mode", "STA SSID", "STA password", "Apply / status", "Back"
  };
  char values[WIFI_MENU_ITEMS][22];
  snprintf(values[0], sizeof(values[0]), "%s", gSet.wifiEn ? "on" : "off");
  snprintf(values[1], sizeof(values[1]), "%s", gSet.wifiAp ? "AP" : "Station");
  if (gSet.staSsid[0]) {
    snprintf(values[2], sizeof(values[2]), "%.18s", gSet.staSsid);
  } else {
    snprintf(values[2], sizeof(values[2]), "(empty)");
  }
  snprintf(values[3], sizeof(values[3]), "%s", gSet.staPass[0] ? "(set)" : "(empty)");
  snprintf(values[4], sizeof(values[4]), "%.18s", gWifiStatus);
  values[5][0] = 0;

  tft.setTextSize(1);
  for (int i = 0; i < WIFI_MENU_ITEMS; i++) {
    int y = 40 + i * 26;
    bool on = (i == sel);
    uint16_t bg = on ? COL_HILITE : COL_BG;
    uint16_t fg = on ? COL_BG : COL_TEXT;
    tft.fillRect(8, y - 4, 304, 20, bg);
    tft.setTextColor(fg, bg);
    tft.setCursor(16, y);
    tft.print(labels[i]);
    if (values[i][0]) {
      tft.setCursor(150, y);
      tft.print(values[i]);
    }
  }

  tft.setTextColor(COL_DIM, COL_BG);
  tft.setCursor(8, 200);
  tft.print(F("AP: ASA-Tester / asa12345"));
  tft.setCursor(8, 214);
  tft.print(F("F+ F- move   RANGE enter"));
}

static void showWifiStatus() {
  tft.fillScreen(COL_BG);
  drawCentered(12, "WiFi status", 2, COL_HILITE);
  tft.setTextSize(1);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(12, 52);
  tft.print(F("Enable: "));
  tft.print(gSet.wifiEn ? "on" : "off");
  tft.setCursor(12, 68);
  tft.print(F("Mode: "));
  tft.print(gSet.wifiAp ? "AP" : "Station");
  tft.setCursor(12, 84);
  tft.print(F("Status: "));
  tft.print(gWifiStatus);
  tft.setCursor(12, 100);
  tft.print(F("IP: "));
  tft.print(wifiIpString());
  tft.setCursor(12, 116);
  tft.print(F("SSID: "));
  tft.print(gSet.wifiAp ? AP_SSID_DEFAULT : gSet.staSsid);
  tft.setCursor(12, 140);
  tft.print(F("Browser: http://"));
  tft.print(wifiIpString());
  tft.setCursor(12, 164);
  tft.print(F("Mirrors the TFT panel + plot."));
  tft.setTextColor(COL_DIM, COL_BG);
  tft.setCursor(12, 214);
  tft.print(F("RANGE back"));

  while (digitalRead(PIN_BTN_RANGE) == LOW) delay(10);
  syncAllButtons();
  for (;;) {
    wifiPoll();
    if (pollMenuButton() == MBTN_RANGE) return;
    delay(5);
  }
}

static void runWifiMenu() {
  int sel = 0;
  drawWifiMenu(sel);
  while (digitalRead(PIN_BTN_UP) == LOW || digitalRead(PIN_BTN_DOWN) == LOW ||
         digitalRead(PIN_BTN_RANGE) == LOW || digitalRead(PIN_BTN_HOLD) == LOW) {
    delay(10);
  }
  syncAllButtons();

  for (;;) {
    wifiPoll();
    MenuButton b = pollMenuButton();
    if (b == MBTN_UP) sel = (sel + WIFI_MENU_ITEMS - 1) % WIFI_MENU_ITEMS;
    else if (b == MBTN_DOWN) sel = (sel + 1) % WIFI_MENU_ITEMS;
    else if (b == MBTN_RANGE) {
      if (sel == 0) {
        gSet.wifiEn = !gSet.wifiEn;
        saveSettings();
        if (gSet.wifiEn) wifiStart();
        else wifiStop();
      } else if (sel == 1) {
        gSet.wifiAp = !gSet.wifiAp;
        saveSettings();
      } else if (sel == 2) {
        runTextEditor("STA SSID", gSet.staSsid, sizeof(gSet.staSsid));
      } else if (sel == 3) {
        runTextEditor("STA password", gSet.staPass, sizeof(gSet.staPass));
      } else if (sel == 4) {
        if (gSet.wifiEn) wifiStart();
        else wifiStop();
        showWifiStatus();
      } else {
        return;
      }
    } else {
      delay(5);
      continue;
    }
    drawWifiMenu(sel);
  }
}

static const int MENU_ITEMS = 7;

static void drawMenu(int sel) {
  tft.fillScreen(COL_BG);
  tft.setTextSize(2);
  tft.setTextColor(COL_HILITE, COL_BG);
  tft.setCursor(16, 6);
  tft.print(F("SETUP"));

  char amp[12];
  formatAmp(amp, sizeof(amp), gSet.ampStep);
  const char *labels[MENU_ITEMS] = {
    "Amplitude", "Fullscreen", "Beam color", "Beam width",
    "WiFi", "Manual", "Exit"
  };
  char values[MENU_ITEMS][16];
  snprintf(values[0], sizeof(values[0]), "%s", amp);
  snprintf(values[1], sizeof(values[1]), "%s", gSet.fullScreen ? "on" : "off");
  snprintf(values[2], sizeof(values[2]), "%s", BEAM_NAMES[gSet.beamColor]);
  snprintf(values[3], sizeof(values[3]), "%u px", (unsigned)gSet.beamWidth);
  snprintf(values[4], sizeof(values[4]), "%s", wifiModeLabel());
  values[5][0] = 0;
  values[6][0] = 0;

  tft.setTextSize(1);
  for (int i = 0; i < MENU_ITEMS; i++) {
    int y = 34 + i * 24;
    bool on = (i == sel);
    uint16_t bg = on ? COL_HILITE : COL_BG;
    uint16_t fg = on ? COL_BG : COL_TEXT;
    tft.fillRect(8, y - 4, 304, 20, bg);
    tft.setTextColor(fg, bg);
    tft.setCursor(16, y);
    tft.print(labels[i]);
    if (values[i][0] != 0) {
      uint16_t vfg = fg;
      if (!on && i == 2) vfg = beamColor();
      tft.setTextColor(vfg, bg);
      tft.setCursor(196, y);
      tft.print(values[i]);
    }
  }

  tft.setTextColor(COL_DIM, COL_BG);
  tft.setCursor(16, 214);
  tft.print(F("F+ F- move     RANGE enter"));
}

// Each page: title then body lines. Null ends the line list.
struct ManualPage {
  const char *title;
  const char *lines[12];
};

static const ManualPage MANUAL[] = {
  {
    "1. What this is",
    {
      "ASA drives an unpowered part with",
      "a 2 Vpp sine and draws its V-I",
      "signature on the screen.",
      "",
      "X = voltage across the part",
      "Y = current through the part",
      "",
      "Use it like a curve tracer for",
      "resistors, caps, diodes and more.",
      nullptr
    }
  },
  {
    "2. Safety first",
    {
      "Test UNPOWERED parts only.",
      "Discharge capacitors before",
      "connecting the probes.",
      "",
      "Black probe is VREF 1.65 V,",
      "not circuit ground.",
      "",
      "Stimulus is +/-1 V peak around",
      "1.65 V. Do not raise gain until",
      "the sine clips the 3.3 V clamps.",
      nullptr
    }
  },
  {
    "3. Boot and setup",
    {
      "Power on shows the splash for 3 s.",
      "Hold RANGE + HOLD through splash",
      "to open this SETUP menu.",
      "",
      "If you skip that chord, a 1 s hint",
      "appears, then the scope starts.",
      "",
      "In SETUP: F+ / F- move, RANGE",
      "enters a line. Exit returns to",
      "the scope. Choices are saved.",
      nullptr
    }
  },
  {
    "4. Front panel",
    {
      "F+ / F-   change frequency",
      "RANGE     next SW1 range label",
      "HOLD      freeze / run the trace",
      "",
      "SW1 is a rotary switch. Set it to",
      "the same value the panel shows.",
      "The ESP32 does not switch ohms,",
      "it only scales the Y axis.",
      "",
      "Serial 115200: u d r h ?",
      nullptr
    }
  },
  {
    "5. Probes and ranges",
    {
      "RED  = top of the part (VDUT)",
      "BLK  = VREF 1.65 V virtual ground",
      "",
      "SW1 ranges and short peak I:",
      "  100R   about 9 mA",
      "  1k     about 1 mA",
      "  10k    about 100 uA",
      "  100k   about 10 uA",
      "",
      "Start on 1k / 100 Hz.",
      nullptr
    }
  },
  {
    "6. First-time setup",
    {
      "1. SETUP > Amplitude near 0.57V",
      "   (default). That is the Waveform",
      "   click SMA into the opamp.",
      "2. Probes open, no part fitted.",
      "3. 100 Hz, SW1 and panel on 1k.",
      "4. Trim RV1 until Vpp reads 2.00",
      "   and the open line hits left and",
      "   right edges of the graticule.",
      "Gain = 1+(15k+RV1)/10k ~ 2.5..4.5",
      nullptr
    }
  },
  {
    "7. Check the trim",
    {
      "Open probes: horizontal line,",
      "Vpp about 2.00 V.",
      "",
      "Short probes: vertical line.",
      "",
      "Known 1.00k on 1k range: diagonal",
      "and R reading near 1k.",
      "",
      "Stay near 0.57 V at the jack so",
      "RV1 can make 2 Vpp without clip.",
      nullptr
    }
  },
  {
    "8. Wire the Waveform click",
    {
      "SDI GPIO13  SCK GPIO14",
      "FSN GPIO21  (mikroBUS RST)",
      "CS  GPIO16  (AD5227 amplitude)",
      "3V3 only / GND  OEN leave open",
      "Output is the SMA jack.",
      "",
      "Do not put DevKit 5 V on the",
      "click 3.3 V pin.",
      "Drive CS or the pot mutes SMA",
      "while the AD9833 is written.",
      nullptr
    }
  },
  {
    "9. Wire display and sense",
    {
      "ILI9341: SCK18 MOSI23 MISO19",
      "CS5 DC22 RST4  LED via 100R",
      "VCC and logic from 3.3 V.",
      "",
      "ADC1: 34 VDUT  35 VDRV  32 VREF",
      "each through 1k + BAT54S clamp.",
      "",
      "Opamp from DevKit 5 V so the",
      "100R range can source ~10 mA.",
      "All grounds to ESP32 GND.",
      nullptr
    }
  },
  {
    "10. Read the curves",
    {
      "Short     vertical line",
      "Open      horizontal to the edges",
      "Resistor  diagonal (45 deg = Rsw1)",
      "Cap       ellipse, current leads",
      "Inductor  ellipse the other way",
      "Diode     knee in one quadrant",
      "",
      "Prefer 50..500 Hz for numbers.",
      "Above 1 kHz a resistor can look",
      "slightly elliptical (ADC skew).",
      nullptr
    }
  },
  {
    "11. First parts to try",
    {
      "1k resistor, SW1 1k, 100 Hz",
      "  -> diagonal, R near 1k",
      "",
      "100 nF, SW1 10k, 100 Hz",
      "  -> ellipse, Xc about 16k",
      "",
      "1N4148 anode on RED, 1k, 100 Hz",
      "  -> knee, anode at RED",
      "",
      "LEDs / zeners above 1 V often",
      "look open at this stimulus.",
      nullptr
    }
  },
  {
    "12. Display and WiFi",
    {
      "Amplitude  jack level into opamp",
      "Fullscreen / beam color / width",
      "WiFi  AP or Station + web mirror",
      "  AP: ASA-Tester / asa12345",
      "  Browser shows panel + plot",
      "Manual   this guide",
      "Exit     start the scope",
      "",
      "FW V1.1 2026/12  ingmarsretro",
      "Board: ESP32-WROOM Dev Module",
      nullptr
    }
  },
};

static const int MANUAL_PAGES = sizeof(MANUAL) / sizeof(MANUAL[0]);

static void drawManualPage(int page) {
  if (page < 0) page = 0;
  if (page >= MANUAL_PAGES) page = MANUAL_PAGES - 1;
  const ManualPage &p = MANUAL[page];

  tft.fillScreen(COL_BG);
  tft.setTextSize(1);
  tft.setTextColor(COL_HILITE, COL_BG);
  tft.setCursor(8, 6);
  tft.print(p.title);

  char bar[20];
  snprintf(bar, sizeof(bar), "%d/%d", page + 1, MANUAL_PAGES);
  tft.setTextColor(COL_DIM, COL_BG);
  tft.setCursor(SCREEN_W - 8 - (int)strlen(bar) * 6, 6);
  tft.print(bar);

  tft.drawFastHLine(8, 18, SCREEN_W - 16, COL_DIM);

  tft.setTextColor(COL_TEXT, COL_BG);
  int y = 28;
  for (int i = 0; p.lines[i] != nullptr && y <= SCREEN_H - 28; i++) {
    tft.setCursor(8, y);
    tft.print(p.lines[i]);
    y += 16;
  }

  tft.setTextColor(COL_DIM, COL_BG);
  tft.setCursor(8, SCREEN_H - 12);
  tft.print(F("F+ next  F- prev  RANGE back"));
}

static void showManual() {
  int page = 0;
  drawManualPage(page);
  while (digitalRead(PIN_BTN_UP) == LOW || digitalRead(PIN_BTN_DOWN) == LOW ||
         digitalRead(PIN_BTN_RANGE) == LOW || digitalRead(PIN_BTN_HOLD) == LOW) {
    delay(10);
  }
  syncAllButtons();

  for (;;) {
    MenuButton b = pollMenuButton();
    if (b == MBTN_UP && page < MANUAL_PAGES - 1) {
      page++;
      drawManualPage(page);
    } else if (b == MBTN_DOWN && page > 0) {
      page--;
      drawManualPage(page);
    } else if (b == MBTN_RANGE) {
      return;
    } else {
      delay(5);
    }
  }
}

static void drawAmpEditor() {
  tft.fillScreen(COL_BG);
  drawCentered(8, "DDS amplitude", 2, COL_HILITE);
  char amp[12];
  formatAmp(amp, sizeof(amp), gSet.ampStep);
  drawCentered(36, amp, 3, ILI9341_WHITE);
  char step[24];
  snprintf(step, sizeof(step), "step %u of 63", (unsigned)gSet.ampStep);
  drawCentered(64, step, 1, COL_DIM);

  tft.setTextSize(1);
  tft.setTextColor(COL_TEXT, COL_BG);
  tft.setCursor(12, 86);
  tft.print(F("F+ F- change      RANGE save"));
  tft.setCursor(12, 108);
  tft.print(F("Jack voltage into the opamp."));
  tft.setCursor(12, 122);
  tft.print(F("Probes open, no part fitted."));
  tft.setCursor(12, 136);
  tft.print(F("Trim RV1 until Vpp reads 2.00."));
  tft.setCursor(12, 154);
  tft.print(F("Gain = 1+(15k+RV1)/10k"));
  tft.setCursor(12, 168);
  tft.print(F("RV1 0..20k is about 2.5 to 4.5."));
  tft.setCursor(12, 186);
  tft.print(F("Stay near 0.57V. That gain can"));
  tft.setCursor(12, 200);
  tft.print(F("then make 2Vpp without clipping."));
}

static void drawBeamEditor(bool colorMode) {
  tft.fillScreen(COL_BG);
  drawCentered(12, colorMode ? "Beam color" : "Beam width", 2, COL_HILITE);
  if (colorMode) {
    drawCentered(52, BEAM_NAMES[gSet.beamColor], 3, beamColor());
  } else {
    char w[12];
    snprintf(w, sizeof(w), "%u px", (unsigned)gSet.beamWidth);
    drawCentered(52, w, 3, beamColor());
  }
  strokeLine(36, 110, 284, 150, beamColor());
  strokeLine(36, 150, 284, 110, beamColor());
  drawCentered(176, "F+ F- change", 1, COL_TEXT);
  drawCentered(192, "RANGE save", 1, COL_TEXT);
  drawCentered(214, "grid color and spacing stay", 1, COL_DIM);
}

static void editAmplitude() {
  drawAmpEditor();
  for (;;) {
    MenuButton b = pollMenuButton();
    if (b == MBTN_UP && gSet.ampStep < 63) {
      gSet.ampStep++;
      potSet(gSet.ampStep);
      drawAmpEditor();
    } else if (b == MBTN_DOWN && gSet.ampStep > 0) {
      gSet.ampStep--;
      potSet(gSet.ampStep);
      drawAmpEditor();
    } else if (b == MBTN_RANGE) {
      saveSettings();
      return;
    }
    delay(5);
  }
}

static void editBeam(bool colorMode) {
  drawBeamEditor(colorMode);
  for (;;) {
    MenuButton b = pollMenuButton();
    bool changed = false;
    if (colorMode) {
      if (b == MBTN_UP) {
        gSet.beamColor = (uint8_t)((gSet.beamColor + 1) % BEAM_COUNT);
        changed = true;
      } else if (b == MBTN_DOWN) {
        gSet.beamColor = (uint8_t)((gSet.beamColor + BEAM_COUNT - 1) % BEAM_COUNT);
        changed = true;
      }
    } else if (b == MBTN_UP && gSet.beamWidth < BEAM_WIDTH_MAX) {
      gSet.beamWidth++;
      changed = true;
    } else if (b == MBTN_DOWN && gSet.beamWidth > 1) {
      gSet.beamWidth--;
      changed = true;
    }
    if (b == MBTN_RANGE) {
      saveSettings();
      return;
    }
    if (changed) drawBeamEditor(colorMode);
    delay(5);
  }
}

static void runSetupMenu() {
  int sel = 0;
  drawMenu(sel);
  while (digitalRead(PIN_BTN_UP) == LOW || digitalRead(PIN_BTN_DOWN) == LOW ||
         digitalRead(PIN_BTN_RANGE) == LOW || digitalRead(PIN_BTN_HOLD) == LOW) {
    delay(10);
  }
  syncAllButtons();

  for (;;) {
    MenuButton b = pollMenuButton();
    if (b == MBTN_UP) sel = (sel + MENU_ITEMS - 1) % MENU_ITEMS;
    else if (b == MBTN_DOWN) sel = (sel + 1) % MENU_ITEMS;
    else if (b == MBTN_RANGE) {
      if (sel == 0) editAmplitude();
      else if (sel == 1) {
        gSet.fullScreen = !gSet.fullScreen;
        saveSettings();
      } else if (sel == 2) editBeam(true);
      else if (sel == 3) editBeam(false);
      else if (sel == 4) runWifiMenu();
      else if (sel == 5) showManual();
      else return;
    } else {
      delay(5);
      continue;
    }
    drawMenu(sel);
  }
}

// ---------------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  delay(50);
  Serial.println(F("ASA component tester"));

  pinMode(PIN_BTN_UP, INPUT_PULLUP);
  pinMode(PIN_BTN_DOWN, INPUT_PULLUP);
  pinMode(PIN_BTN_RANGE, INPUT_PULLUP);
  pinMode(PIN_BTN_HOLD, INPUT_PULLUP);
  pinMode(PIN_V_DUT, INPUT);
  pinMode(PIN_V_DRV, INPUT);
  pinMode(PIN_V_REF, INPUT);

  analogReadResolution(12);
  setAdcAttenuation(PIN_V_DUT);
  setAdcAttenuation(PIN_V_DRV);
  setAdcAttenuation(PIN_V_REF);

  loadSettings();

  SPI.begin(18, 19, 23, PIN_TFT_CS);
  tft.begin(TFT_SPI_HZ);
  tft.setRotation(1);
  tft.setTextWrap(false);

  drawSplash();
  uint32_t splashAt = millis();

  ddsBegin();
  Serial.println(F("DDS sine running"));
  measureSampleRate();

  bool enterSetup = awaitSetupChord(splashAt, 3000);
  ddsApply();

  if (enterSetup) {
    Serial.println(F("Setup"));
    runSetupMenu();
  } else {
    drawBootHint();
    delay(1000);
  }

  syncAllButtons();
  if (gSet.wifiEn) wifiStart();
  drawChrome();
}

void loop() {
  pollSerial();
  handleButtons();
  wifiPoll();

  static bool holdShown = false;
  if (!gHold) {
    if (holdShown) drawHoldBadge(false);
    holdShown = false;
    capture();
    handleButtons();
    wifiPoll();
    analyse();
    drawPlot();
    wifiPoll();
    logSerial();
  } else if (!holdShown) {
    if (!gSet.fullScreen) drawPanel();
    else drawHoldBadge(true);
    holdShown = true;
    delay(15);
  } else {
    wifiPoll();
    delay(5);
  }
}
