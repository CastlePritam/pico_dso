/*
 * ================================================================
 *  Pi Pico DSO — Full-featured Oscilloscope
 * ================================================================
 *  Hardware:
 *    Display  : ST7789 320x240 (SPI)
 *               DC=GP16, RST=GP17, SCK=GP18, MOSI=GP19, CS=GP20
 *    Encoder1 : GP6 (A), GP7 (B)  → Time/Div
 *    Encoder2 : GP9 (A), GP10 (B) → Volt/Div
 *    Stop/Run : GP13 (active LOW)
 *    ADC In   : GP26 (ADC0), op-amp biased to VREF (1.65V)
 *
 *  Libraries (install via Arduino Library Manager):
 *    - TFT_eSPI  (Bodmer)       — configure via User_Setup.h
 *    - No other libs needed
 *
 *  Board: Raspberry Pi Pico (Earle Philhower core)
 * ================================================================
 */

#include <Arduino.h>
#include <TFT_eSPI.h>
#include <SPI.h>
#include <hardware/adc.h>

// ─── Pin Definitions ─────────────────────────────────────────────
#define ADC_PIN       26     // Analog input (ADC0)
#define ENC1_A         6     // Encoder 1 — Time/Div
#define ENC1_B         7
#define ENC2_A         9     // Encoder 2 — Volt/Div
#define ENC2_B        10
#define BTN_STOP      13     // Stop/Run toggle (active LOW)

// ─── Display Layout ──────────────────────────────────────────────
#define SCR_W         320
#define SCR_H         240
#define GRID_X         38    // Left margin (Y-axis labels)
#define GRID_Y          8    // Top margin
#define GRID_W        274    // 8 horizontal divisions × ~34px
#define GRID_H        192    // 6 vertical divisions × 32px
#define STATUS_Y      (GRID_Y + GRID_H + 6)
#define H_DIVS          8    // horizontal divisions
#define V_DIVS          6    // vertical divisions
#define DIV_W         (GRID_W / H_DIVS)
#define DIV_H         (GRID_H / V_DIVS)
#define SAMPLES       GRID_W // one sample per pixel column

// ─── Colors ──────────────────────────────────────────────────────
#define C_BG          TFT_BLACK
#define C_GRID        0x2124   // dim gray
#define C_AXIS        0x4208   // brighter gray
#define C_WAVE        TFT_GREEN
#define C_TEXT        TFT_WHITE
#define C_LABEL       TFT_CYAN
#define C_TRIG        TFT_YELLOW
#define C_RUN         TFT_GREEN
#define C_STOP        TFT_RED

// ─── Time/Div Table ──────────────────────────────────────────────
// Total capture time = timeDivUs[idx] × H_DIVS
const uint32_t timeDivUs[] = {
   10, 20, 50, 100, 200, 500,
  1000, 2000, 5000, 10000, 20000, 50000
};
const char* timeDivStr[] = {
  "10us","20us","50us","100us","200us","500us",
  "1ms","2ms","5ms","10ms","20ms","50ms"
};
#define TIME_STEPS  (sizeof(timeDivUs)/sizeof(timeDivUs[0]))

// ─── Volt/Div Table ──────────────────────────────────────────────
// mV per division (6 vertical divs shown)
const uint16_t voltDivMv[] = {
  50, 100, 200, 500, 1000, 2000, 3300
};
const char* voltDivStr[] = {
  "50mV","100mV","200mV","500mV","1V","2V","3.3V"
};
#define VOLT_STEPS  (sizeof(voltDivMv)/sizeof(voltDivMv[0]))

// ─── Globals ─────────────────────────────────────────────────────
TFT_eSPI  tft;
TFT_eSprite spr(&tft);    // full-screen double-buffer sprite

uint16_t adcBuf[SAMPLES];     // live capture buffer
uint16_t dispBuf[SAMPLES];    // displayed buffer (frozen on STOP)

volatile int  timeDivIdx  = 3;   // default 100 us/div
volatile int  voltDivIdx  = 4;   // default 1 V/div
volatile bool running     = true;
volatile bool needRedraw  = true;

// Trigger
#define TRIG_LEVEL  2048         // 12-bit midscale ≈ 1.65V (VREF)
#define TRIG_TIMEOUT_US 20000UL  // give up after 20ms, free-run

// Encoder state machine
uint8_t enc1State = 0;
uint8_t enc2State = 0;

// Button debounce
bool    lastBtnRaw = HIGH;
uint32_t btnDebounceMs = 0;
#define DEBOUNCE_MS 50

// ─── Encoder (4-step gray-code table) ───────────────────────────
// Returns +1, -1, or 0
static const int8_t encTable[16] = {
  0, -1, +1,  0,
 +1,  0,  0, -1,
 -1,  0,  0, +1,
  0, +1, -1,  0
};

int8_t pollEncoder(uint8_t pinA, uint8_t pinB, uint8_t &state) {
  uint8_t a = digitalRead(pinA);
  uint8_t b = digitalRead(pinB);
  uint8_t newState = (state << 2) | (a << 1) | b;
  state = newState & 0x0F;
  return encTable[state];
}

// ─── ADC Capture with Trigger ────────────────────────────────────
void captureWaveform() {
  // Sample period in microseconds
  // Total window = H_DIVS × timeDivUs[timeDivIdx]
  // Spread over SAMPLES pixels
  uint32_t totalUs = (uint32_t)H_DIVS * timeDivUs[timeDivIdx];
  uint32_t periodUs = totalUs / SAMPLES;
  if (periodUs == 0) periodUs = 1;

  // ── Trigger: wait for rising edge through TRIG_LEVEL ──────────
  uint32_t tTimeout = micros();
  int prevRaw = adc_read();
  bool triggered = false;

  while ((micros() - tTimeout) < TRIG_TIMEOUT_US) {
    int curRaw = adc_read();
    if (prevRaw < TRIG_LEVEL && curRaw >= TRIG_LEVEL) {
      triggered = true;
      break;
    }
    prevRaw = curRaw;
  }
  // If no trigger, free-run (sample immediately)

  // ── Sample loop ───────────────────────────────────────────────
  uint32_t tStart = micros();
  for (int i = 0; i < SAMPLES; i++) {
    adcBuf[i] = adc_read();
    // Tight busy-wait for precise timing
    uint32_t tNext = tStart + (uint32_t)(i + 1) * periodUs;
    while (micros() < tNext);
  }
}

// ─── Draw Grid ───────────────────────────────────────────────────
void drawGrid() {
  spr.fillSprite(C_BG);

  // Vertical division lines
  for (int i = 0; i <= H_DIVS; i++) {
    int x = GRID_X + i * DIV_W;
    uint16_t col = (i == 0 || i == H_DIVS) ? C_AXIS : C_GRID;
    spr.drawFastVLine(x, GRID_Y, GRID_H, col);
    // Tick on center horizontal
    if (i > 0 && i < H_DIVS) {
      for (int t = -2; t <= 2; t++)
        spr.drawPixel(x, GRID_Y + GRID_H/2 + t, C_AXIS);
    }
  }

  // Horizontal division lines
  for (int j = 0; j <= V_DIVS; j++) {
    int y = GRID_Y + j * DIV_H;
    uint16_t col = (j == 0 || j == V_DIVS) ? C_AXIS : C_GRID;
    spr.drawFastHLine(GRID_X, y, GRID_W, col);
    // Tick on center vertical
    if (j > 0 && j < V_DIVS) {
      for (int t = -2; t <= 2; t++)
        spr.drawPixel(GRID_X + GRID_W/2 + t, y, C_AXIS);
    }
  }

  // Center crosshair dots every half-div
  for (int i = 1; i < H_DIVS * 2; i++) {
    int x = GRID_X + i * DIV_W / 2;
    spr.drawPixel(x, GRID_Y + GRID_H/2, C_AXIS);
  }
  for (int j = 1; j < V_DIVS * 2; j++) {
    int y = GRID_Y + j * DIV_H / 2;
    spr.drawPixel(GRID_X + GRID_W/2, y, C_AXIS);
  }
}

// ─── Draw Waveform ───────────────────────────────────────────────
void drawWaveform() {
  // 3.3V reference, 12-bit ADC → 0–4095 maps to 0–3300mV
  // Op-amp biases input to VREF (1.65V) so 2048 = 0V AC
  // Vertical: center of grid = ADC 2048
  // pixPerMv = DIV_H / voltDivMv[voltDivIdx]

  float pixPerMv = (float)DIV_H / (float)voltDivMv[voltDivIdx];
  float mvPerLsb = 3300.0f / 4095.0f;
  int   centerY  = GRID_Y + GRID_H / 2;

  int px = -1, py = -1;
  for (int i = 0; i < SAMPLES; i++) {
    int x = GRID_X + i;
    // Offset from midscale in mV
    float mv = ((int)dispBuf[i] - 2048) * mvPerLsb;
    int y = centerY - (int)(mv * pixPerMv);

    // Clamp to grid
    y = constrain(y, GRID_Y, GRID_Y + GRID_H - 1);

    if (px >= 0) {
      spr.drawLine(px, py, x, y, C_WAVE);
    }
    px = x;
    py = y;
  }
}

// ─── Draw Y-Axis Labels ──────────────────────────────────────────
void drawYLabels() {
  spr.setTextColor(C_LABEL, C_BG);
  spr.setTextSize(1);

  for (int j = 0; j <= V_DIVS; j++) {
    int y = GRID_Y + j * DIV_H;
    // Voltage at this grid line (top=+3div, bottom=-3div)
    float labelMv = (float)(V_DIVS/2 - j) * voltDivMv[voltDivIdx];

    char buf[10];
    if (abs((int)labelMv) >= 1000)
      snprintf(buf, sizeof(buf), "%.1fV", labelMv / 1000.0f);
    else
      snprintf(buf, sizeof(buf), "%dmV", (int)labelMv);

    // Right-align in left margin
    int tw = strlen(buf) * 6;
    spr.setCursor(GRID_X - tw - 2, y - 3);
    spr.print(buf);
  }
}

// ─── Measure & Display Stats ─────────────────────────────────────
struct WaveStats {
  float vmax, vmin, vpp, vrms, freq;
};

WaveStats measureStats() {
  float mvPerLsb = 3300.0f / 4095.0f;
  float totalUs  = (float)(H_DIVS * timeDivUs[timeDivIdx]);
  float sampleUs = totalUs / SAMPLES;

  uint16_t maxRaw = 0, minRaw = 4095;
  float    sumSq  = 0;

  for (int i = 0; i < SAMPLES; i++) {
    if (dispBuf[i] > maxRaw) maxRaw = dispBuf[i];
    if (dispBuf[i] < minRaw) minRaw = dispBuf[i];
    float mv = ((int)dispBuf[i] - 2048) * mvPerLsb;
    sumSq += mv * mv;
  }

  WaveStats s;
  s.vmax = (maxRaw - 2048) * mvPerLsb;
  s.vmin = (minRaw - 2048) * mvPerLsb;
  s.vpp  = (maxRaw - minRaw) * mvPerLsb;
  s.vrms = sqrtf(sumSq / SAMPLES);

  // Frequency: count rising zero crossings
  int crossings = 0;
  for (int i = 1; i < SAMPLES; i++) {
    if ((int)dispBuf[i-1] < 2048 && (int)dispBuf[i] >= 2048)
      crossings++;
  }
  float windowSec = totalUs / 1000000.0f;
  s.freq = (crossings > 0) ? (crossings / windowSec) : 0;

  return s;
}

// ─── Draw Status Bar ─────────────────────────────────────────────
void drawStatus() {
  WaveStats st = measureStats();

  // ── Top info bar (above grid, right side) ────────────────────
  spr.setTextSize(1);

  // Time/div — bottom left
  spr.setTextColor(TFT_YELLOW, C_BG);
  spr.setCursor(GRID_X, STATUS_Y);
  spr.printf("T/Div: %s", timeDivStr[timeDivIdx]);

  // Volt/div — bottom center-left
  spr.setTextColor(TFT_CYAN, C_BG);
  spr.setCursor(GRID_X + 90, STATUS_Y);
  spr.printf("V/Div: %s", voltDivStr[voltDivIdx]);

  // Run/Stop — bottom center-right
  if (running) {
    spr.setTextColor(C_RUN, C_BG);
    spr.setCursor(GRID_X + 185, STATUS_Y);
    spr.print("[RUN ]");
  } else {
    spr.setTextColor(C_STOP, C_BG);
    spr.setCursor(GRID_X + 185, STATUS_Y);
    spr.print("[STOP]");
  }

  // ── Second status row: measurements ──────────────────────────
  int y2 = STATUS_Y + 10;
  spr.setTextSize(1);

  // Vpp
  spr.setTextColor(TFT_MAGENTA, C_BG);
  spr.setCursor(GRID_X, y2);
  if (st.vpp >= 1000)
    spr.printf("Vpp=%.2fV", st.vpp / 1000.0f);
  else
    spr.printf("Vpp=%.0fmV", st.vpp);

  // Vrms
  spr.setTextColor(TFT_ORANGE, C_BG);
  spr.setCursor(GRID_X + 90, y2);
  if (st.vrms >= 1000)
    spr.printf("Vrms=%.2fV", st.vrms / 1000.0f);
  else
    spr.printf("Vrms=%.0fmV", st.vrms);

  // Freq
  spr.setTextColor(TFT_WHITE, C_BG);
  spr.setCursor(GRID_X + 185, y2);
  if (st.freq >= 1000)
    spr.printf("F=%.1fkHz", st.freq / 1000.0f);
  else
    spr.printf("F=%.0fHz", st.freq);

  // ── Trigger indicator line ────────────────────────────────────
  // Small 'T' arrow on right axis at trigger level
  int trigY = GRID_Y + GRID_H / 2;  // trigger at midscale
  spr.drawFastHLine(GRID_X + GRID_W, trigY, 4, C_TRIG);
  spr.fillTriangle(
    GRID_X + GRID_W + 4, trigY - 3,
    GRID_X + GRID_W + 4, trigY + 3,
    GRID_X + GRID_W + 8, trigY,
    C_TRIG
  );
}

// ─── Setup ───────────────────────────────────────────────────────
void setup() {
  Serial.begin(115200);

  // ADC — use hardware ADC for speed
  adc_init();
  adc_gpio_init(ADC_PIN);
  adc_select_input(0);  // ADC0 = GPIO26

  // Encoders
  pinMode(ENC1_A, INPUT_PULLUP);
  pinMode(ENC1_B, INPUT_PULLUP);
  pinMode(ENC2_A, INPUT_PULLUP);
  pinMode(ENC2_B, INPUT_PULLUP);

  // Stop/Run button
  pinMode(BTN_STOP, INPUT_PULLUP);

  // Init encoder states
  enc1State = ((digitalRead(ENC1_A) << 1) | digitalRead(ENC1_B)) & 0x03;
  enc2State = ((digitalRead(ENC2_A) << 1) | digitalRead(ENC2_B)) & 0x03;

  // Display
  tft.init();
  tft.setRotation(1);      // landscape
  tft.fillScreen(C_BG);
  tft.setTextFont(1);

  // Splash screen
  tft.setTextColor(TFT_CYAN, C_BG);
  tft.setTextSize(2);
  tft.setCursor(60, 90);
  tft.print("Pi Pico DSO");
  tft.setTextSize(1);
  tft.setTextColor(TFT_WHITE, C_BG);
  tft.setCursor(90, 120);
  tft.print("Initializing...");
  delay(800);

  // Create full-screen double-buffer sprite
  spr.createSprite(SCR_W, SCR_H);
  spr.setTextFont(1);

  // Initial capture
  captureWaveform();
  memcpy(dispBuf, adcBuf, sizeof(adcBuf));
}

// ─── Loop ────────────────────────────────────────────────────────
void loop() {
  // ── Poll Encoder 1 (Time/Div) ──────────────────────────────
  int8_t d1 = pollEncoder(ENC1_A, ENC1_B, enc1State);
  if (d1 != 0) {
    timeDivIdx = constrain(timeDivIdx - d1, 0, (int)TIME_STEPS - 1);
    // -d1 so CW = faster (smaller time/div)
    needRedraw = true;
  }

  // ── Poll Encoder 2 (Volt/Div) ──────────────────────────────
  int8_t d2 = pollEncoder(ENC2_A, ENC2_B, enc2State);
  if (d2 != 0) {
    voltDivIdx = constrain(voltDivIdx - d2, 0, (int)VOLT_STEPS - 1);
    needRedraw = true;
  }

  // ── Stop/Run Button (debounced) ────────────────────────────
  bool btnRaw = digitalRead(BTN_STOP);
  if (lastBtnRaw == HIGH && btnRaw == LOW) {
    if (millis() - btnDebounceMs > DEBOUNCE_MS) {
      running = !running;
      btnDebounceMs = millis();
      needRedraw = true;
    }
  }
  lastBtnRaw = btnRaw;

  // ── Capture new waveform (only while running) ──────────────
  if (running) {
    captureWaveform();
    memcpy(dispBuf, adcBuf, sizeof(adcBuf));
    needRedraw = true;
  }

  // ── Render ────────────────────────────────────────────────
  if (needRedraw) {
    drawGrid();
    drawYLabels();
    drawWaveform();
    drawStatus();
    spr.pushSprite(0, 0);
    needRedraw = false;
  }
}
