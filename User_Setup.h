/*
 * ================================================================
 *  TFT_eSPI — User_Setup.h
 *  Place this file inside: Arduino/libraries/TFT_eSPI/
 *  (replace the existing User_Setup.h)
 * ================================================================
 *  Board   : Raspberry Pi Pico (Earle Philhower core)
 *  Display : ST7789  320×240
 *  SPI     : Hardware SPI1
 *
 *  Wiring from schematic:
 *    GP16 → DC    (Data/Command select)
 *    GP17 → RST   (Reset)
 *    GP18 → SCK   (SPI Clock)
 *    GP19 → MOSI  (SPI Data)
 *    GP20 → CS    (Chip Select)
 *    GP21 → LED   (Backlight — tie to 3.3V via 330Ω or drive HIGH)
 * ================================================================
 */

// ── Driver ──────────────────────────────────────────────────────
#define ST7789_DRIVER          // ST7789 320×240

// ── Display dimensions ──────────────────────────────────────────
#define TFT_WIDTH  240
#define TFT_HEIGHT 320

// Swap if rotated: with setRotation(1) the sketch treats it as 320×240
// #define TFT_WIDTH  320
// #define TFT_HEIGHT 240

// ── Pin assignments ─────────────────────────────────────────────
#define TFT_CS   20    // GP20
#define TFT_DC   16    // GP16
#define TFT_RST  17    // GP17
#define TFT_MOSI 19    // GP19  (SPI1 TX)
#define TFT_SCLK 18    // GP18  (SPI1 SCK)
// TFT_MISO not used (display is write-only)

// ── SPI Port ─────────────────────────────────────────────────────
// GP18/GP19 belong to SPI1 on the Pico
// Uncomment to force SPI1 if library doesn't auto-detect:
// #define TFT_SPI_PORT 1

// ── SPI Speed ────────────────────────────────────────────────────
#define SPI_FREQUENCY       62500000   // 62.5 MHz — max stable on Pico SPI1
#define SPI_READ_FREQUENCY   8000000   // not used (no reads)

// ── Color order ──────────────────────────────────────────────────
// ST7789 typically uses BGR. If colors look wrong, swap this.
#define TFT_RGB_ORDER TFT_BGR          // or TFT_RGB

// ── Fonts ────────────────────────────────────────────────────────
#define LOAD_GLCD    // Font 1 (built-in, 5×8)
#define LOAD_FONT2   // Font 2 (13px)
#define LOAD_FONT4   // Font 4 (26px)
#define SMOOTH_FONT  // Anti-aliased font support

// ── Enable sprite (DMA) ──────────────────────────────────────────
#define SUPPORT_TRANSACTIONS
