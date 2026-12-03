// KCP temperature dials V3 - Waveshare ESP32-S3-Touch-AMOLED-1.75 (466 x 466 round)
// Top: coolant   Left: engine oil   Right: gearbox oil.
// Anti-aliased arcs, zone strips, needle markers, icons and sharp anti-aliased numbers.
//
// Files in the sketch folder:
//   KCP_Temp_Dials_V3.ino   this file (hardware, CAN, touch)
//   dials_ui.h              the dashboard drawing
//   kcp_aa.h                anti-aliased shapes + text
//   kcp_aafonts.h           generated fonts (tools/gen_aafonts.py)
//   kcp_fonts.h, kcp_small.h   your existing fonts (only used for the start-up logo)

#include <Arduino.h>
#include <Arduino_GFX_Library.h>
#include <Wire.h>
#include <math.h>
#include <string.h>
#include "TouchDrvCST.hpp"
#include "driver/twai.h"
#include "esp_task_wdt.h"
#include "esp_heap_caps.h"

#include "kcp_fonts.h"
#include "kcp_small.h"

#define DEBUG_SERIAL 1
#if DEBUG_SERIAL
  #define DBG(...) Serial.printf(__VA_ARGS__)
  #define DBGLN(s) Serial.println(s)
#else
  #define DBG(...) do {} while (0)
  #define DBGLN(s) do {} while (0)
#endif

// 1 = animate fake temperatures (no CAN needed), 0 = real CAN data
#define TEMP_DEMO 0

// --- CAN (unchanged) ----------------------------------------------------------
constexpr gpio_num_t CAN_TX_PIN = GPIO_NUM_17;
constexpr gpio_num_t CAN_RX_PIN = GPIO_NUM_16;
#define CAN_MODE TWAI_MODE_NORMAL
constexpr uint32_t CAN_ID_DISPLAY = 0x700;
constexpr uint8_t IDX_TRANS_OIL = 3;
constexpr uint8_t IDX_ENGINE_OIL = 4;
constexpr uint32_t CAN_ID_EXTRA = 0x701;
struct Sig { uint8_t byte; uint8_t len; float scale; float offset; };
constexpr Sig SIG_COOLANT = {0, 1, 1.0f, 0.0f};
constexpr unsigned long CAN_TIMEOUT = 1000;
constexpr float SMOOTH = 0.2f;

// --- display ----------------------------------------------------------------
constexpr int8_t LCD_CS = 12, LCD_SCLK = 38, LCD_SDIO0 = 4, LCD_SDIO1 = 5, LCD_SDIO2 = 6, LCD_SDIO3 = 7, LCD_RESET = 39;
constexpr int16_t LCD_W = 466, LCD_H = 466;
Arduino_DataBus *bus = new Arduino_ESP32QSPI(LCD_CS, LCD_SCLK, LCD_SDIO0, LCD_SDIO1, LCD_SDIO2, LCD_SDIO3);
Arduino_CO5300 *panel = new Arduino_CO5300(bus, LCD_RESET, 0, LCD_W, LCD_H, 6, 0, 0, 0);
Arduino_Canvas *gfx = new Arduino_Canvas(LCD_W, LCD_H, panel);

uint16_t *fbPtr = nullptr;      // canvas framebuffer
uint16_t *bgPtr = nullptr;      // cached static background
#include "dials_ui.h"

// --- touch / brightness (unchanged) -------------------------------------------
constexpr uint8_t BRIGHTNESS = 200;
constexpr int8_t TP_INT = 11, TP_RESET = 40, I2C_SDA = 15, I2C_SCL = 14;
constexpr uint8_t TOUCH_ADDR = 0x5A;
constexpr unsigned long TOUCH_RETRY_MS = 2000;
constexpr int16_t BRIGHTNESS_BUTTON_X = 233, BRIGHTNESS_BUTTON_Y = 445, BRIGHTNESS_BUTTON_R = 16;
constexpr int16_t SLIDER_X1 = 70, SLIDER_X2 = 396, SLIDER_Y = 300, SLIDER_HIT = 45;
constexpr unsigned long BRIGHTNESS_UI_TIMEOUT = 3000;
TouchDrvCST92xx touch;
int16_t touchX[5] = {}, touchY[5] = {};
bool touchOk = false, touchWasDown = false, brightnessMenu = false, brightnessUiDirty = true;
unsigned long brightnessLastTouch = 0;
uint8_t brightnessValue = BRIGHTNESS;

// --- burn-in shift ----------------------------------------------------------
constexpr unsigned long SHIFT_PERIOD = 120000;
constexpr int8_t SHIFT_X[] = {0, 3, 3, 0, -3, -3, -3, 0, 3};
constexpr int8_t SHIFT_Y[] = {0, 0, 3, 3, 3, 0, -3, -3, -3};
int16_t ox = 0, oy = 0;
uint8_t shiftStep = 0;

// --- live values ------------------------------------------------------------
uint8_t toil = 0, eoil = 0;
float coolantC = 0;
unsigned long lastFrame = 0, lastExtra = 0, lastDraw = 0;
bool haveFrame = false, haveExtra = false;
float shown[3] = {0, 0, 0};          // 0 = engine oil, 1 = gearbox oil, 2 = coolant
constexpr unsigned long DRAW_INTERVAL = 33;

// --- touch --------------------------------------------------------------------
bool pointInBrightnessButton(int16_t x, int16_t y) {
  const int16_t dx = x - BRIGHTNESS_BUTTON_X, dy = y - BRIGHTNESS_BUTTON_Y, r = BRIGHTNESS_BUTTON_R + 14;
  return dx * dx + dy * dy <= r * r;
}
bool pointInSlider(int16_t x, int16_t y) {
  return x >= SLIDER_X1 - 20 && x <= SLIDER_X2 + 20 && y >= SLIDER_Y - SLIDER_HIT && y <= SLIDER_Y + SLIDER_HIT;
}
void setBrightnessFromTouch(int16_t x) {
  x = constrain(x, SLIDER_X1, SLIDER_X2);
  brightnessValue = (uint8_t)map(x, SLIDER_X1, SLIDER_X2, 1, 255);
  panel->setBrightness(brightnessValue);
  brightnessLastTouch = millis();
  brightnessUiDirty = true;
}
void touchBegin() {
  Wire.begin(I2C_SDA, I2C_SCL);
  pinMode(TP_RESET, OUTPUT);
  digitalWrite(TP_RESET, LOW); delay(50);
  digitalWrite(TP_RESET, HIGH); delay(300);
  touch.setPins(TP_RESET, TP_INT);
  if (!touch.begin(Wire, TOUCH_ADDR, I2C_SDA, I2C_SCL)) { DBGLN("Touch initialization failed!"); touchOk = false; return; }
  touch.setMaxCoordinates(LCD_W, LCD_H);
  touch.setMirrorXY(true, true);
  touchOk = true;
  DBGLN("Touch initialized");
}
void touchService() {
  if (!touchOk) return;
  const uint8_t points = touch.getPoint(touchX, touchY, touch.getSupportTouchPoint());
  const bool down = points > 0;
  if (down) {
    const int16_t x = touchX[0], y = touchY[0];
    brightnessLastTouch = millis();
    if (!brightnessMenu) {
      if (!touchWasDown && pointInBrightnessButton(x, y)) { brightnessMenu = true; brightnessUiDirty = true; }
    } else {
      if (!touchWasDown && pointInBrightnessButton(x, y)) { brightnessMenu = false; brightnessUiDirty = true; }
      else if (pointInSlider(x, y)) setBrightnessFromTouch(x);
    }
  }
  touchWasDown = down;
  if (brightnessMenu && millis() - brightnessLastTouch >= BRIGHTNESS_UI_TIMEOUT) { brightnessMenu = false; brightnessUiDirty = true; }
}

// --- CAN (unchanged) ------------------------------------------------------------
void canBegin() {
  twai_general_config_t g = TWAI_GENERAL_CONFIG_DEFAULT(CAN_TX_PIN, CAN_RX_PIN, CAN_MODE);
  g.rx_queue_len = 64;
  const twai_timing_config_t t = TWAI_TIMING_CONFIG_500KBITS();
  twai_filter_config_t f = {};
  f.acceptance_code = 0; f.acceptance_mask = 0xFFFFFFFF; f.single_filter = true;
  if (twai_driver_install(&g, &t, &f) != ESP_OK) DBGLN("TWAI install failed");
  else if (twai_start() != ESP_OK) DBGLN("TWAI start failed");
  else DBGLN("TWAI CAN started, 500 kbit/s");
}
void canService() {
  static unsigned long last = 0;
  if (millis() - last < 500) return;
  last = millis();
  twai_status_info_t st;
  if (twai_get_status_info(&st) != ESP_OK) return;
  if (st.state == TWAI_STATE_BUS_OFF) { DBGLN("[CAN] BUS OFF - recovery"); twai_initiate_recovery(); }
  else if (st.state == TWAI_STATE_STOPPED) { DBGLN("[CAN] STOPPED - starting"); twai_start(); }
}
void canRead() {
  twai_message_t m;
  while (twai_receive(&m, 0) == ESP_OK) {
    if (m.extd || m.rtr) continue;
    if (m.identifier == CAN_ID_EXTRA) {
      const Sig &s = SIG_COOLANT;
      if (s.byte + s.len <= m.data_length_code) {
        uint32_t raw = m.data[s.byte];
        if (s.len == 2) raw = (raw << 8) | m.data[s.byte + 1];
        coolantC = raw * s.scale + s.offset;
        lastExtra = millis(); haveExtra = true;
      }
      continue;
    }
    if (m.identifier != CAN_ID_DISPLAY || m.data_length_code < 6) continue;
    toil = m.data[IDX_TRANS_OIL];
    eoil = m.data[IDX_ENGINE_OIL];
    lastFrame = millis(); haveFrame = true;
  }
}

// --- screen -------------------------------------------------------------------------
void drawScreen(const bool valid[3], const float val[3], bool live, bool flash) {
  int critical = -1;
  for (int i = 0; i < 3; i++) if (valid[i] && val[i] >= T_RED) { critical = i; break; }

  if (critical >= 0) {
    static const char *msg[3] = { "ENGINE OIL TOO HOT", "GEARBOX OIL TOO HOT", "COOLANT TOO HOT" };
    uiStop(msg[critical], val[critical], flash);
  } else {
    uiFrame(valid, val, live, ox, oy);
  }
  if (!touchOk) aaTextC(F_LBL, "T!", 178 + ox, 445 + oy, U_RED);
  if (critical < 0) uiButton(BRIGHTNESS_BUTTON_X + ox, BRIGHTNESS_BUTTON_Y + oy);
  if (brightnessMenu) uiBrightness(brightnessValue, ox, oy, SLIDER_X1, SLIDER_X2, SLIDER_Y);
  gfx->flush();
}

// --- setup / loop -------------------------------------------------------------------
void setup() {
  Serial.begin(115200);
  Serial.setTxTimeoutMs(0);
  delay(500);
  DBGLN("\nKCP temperature dials V3");

  touchBegin();
  if (!gfx->begin()) DBGLN("Display init failed - is PSRAM enabled?");
  panel->setBrightness(brightnessValue);
  fbPtr = gfx->getFramebuffer();
  bgPtr = (uint16_t *)heap_caps_malloc((size_t)LCD_W * LCD_H * 2, MALLOC_CAP_SPIRAM);
  if (!bgPtr) DBGLN("No PSRAM for the background cache");

  gfx->fillScreen(U_BLACK);
  gfx->setTextSize(1);
  gfx->setFont(&KcpSmall);
  { int16_t x1, y1; uint16_t w, h; gfx->getTextBounds("Build by", 0, 0, &x1, &y1, &w, &h);
    gfx->setTextColor(U_GREY); gfx->setCursor(233 - w / 2 - x1, 190 - y1 - h / 2); gfx->print("Build by"); }
  gfx->setFont(&KcpLogo);
  { int16_t x1, y1; uint16_t w, h; gfx->getTextBounds("KCP", 0, 0, &x1, &y1, &w, &h);
    gfx->setTextColor(U_WHITE); gfx->setCursor(233 - w / 2 - x1, 265 - y1 - h / 2); gfx->print("KCP"); }
  gfx->flush();

  canBegin();
  delay(1500);
  esp_task_wdt_add(NULL);
}

void loop() {
  esp_task_wdt_reset();

#if DEBUG_SERIAL
  static unsigned long lastHeartbeat = 0;
  if (millis() - lastHeartbeat >= 2000) {
    lastHeartbeat = millis();
    Serial.printf("[status] touch=%s frame=%s extra=%s oil=%u gbx=%u cool=%.1f\n", touchOk ? "ok" : "FAILED",
                  haveFrame ? "yes" : "no", haveExtra ? "yes" : "no", eoil, toil, coolantC);
  }
#endif

  static unsigned long lastTouchTry = 0;
  if (!touchOk && millis() - lastTouchTry > TOUCH_RETRY_MS) { lastTouchTry = millis(); touchBegin(); }

  canService();
  canRead();
  touchService();

  const unsigned long now = millis();
  static unsigned long lastShift = 0;
  static bool staticDirty = true;
  bool shifted = false;
  if (now - lastShift >= SHIFT_PERIOD) {
    lastShift = now;
    shiftStep = (shiftStep + 1) % sizeof(SHIFT_X);
    ox = SHIFT_X[shiftStep]; oy = SHIFT_Y[shiftStep];
    shifted = true; staticDirty = true;
  }

  if (now - lastDraw < DRAW_INTERVAL) return;

  const bool live  = haveFrame && (now - lastFrame < CAN_TIMEOUT);
  const bool extra = haveExtra && (now - lastExtra < CAN_TIMEOUT);
  bool valid[3] = { live, live, extra };
  float target[3] = { (float)eoil, (float)toil, coolantC };

#if TEMP_DEMO
  const float t = now / 1000.0f;
  for (int i = 0; i < 3; i++) { valid[i] = true; target[i] = 40 + 100 * (0.5f + 0.5f * sinf(t * 0.3f + i * 1.3f)); }
#endif

  static bool wasValid[3] = {false, false, false};
  for (int i = 0; i < 3; i++) {
    if (valid[i]) { if (!wasValid[i]) shown[i] = target[i]; else shown[i] += (target[i] - shown[i]) * SMOOTH; }
  }

  bool critical = false;
  for (int i = 0; i < 3; i++) if (valid[i] && shown[i] >= T_RED) critical = true;
  const bool flash = critical && ((now / 500) % 2);

  static int lastTenth[3] = {-1, -1, -1};
  static bool lastValid[3] = {false, false, false};
  static bool lastFlash = false, lastTouchOk = false, lastLive = false, first = true;
  bool changed = first || shifted || brightnessUiDirty || flash != lastFlash || touchOk != lastTouchOk || live != lastLive;
  for (int i = 0; i < 3; i++) {
    const int tenth = (int)(shown[i] * 10.0f);
    if (tenth != lastTenth[i] || valid[i] != lastValid[i]) changed = true;
  }

  if (changed) {
    if (staticDirty && bgPtr && fbPtr) { uiStatic(ox, oy); staticDirty = false; }
    for (int i = 0; i < 3; i++) { lastTenth[i] = (int)(shown[i] * 10.0f); lastValid[i] = valid[i]; }
    lastFlash = flash; lastTouchOk = touchOk; lastLive = live; first = false;
    drawScreen(valid, shown, live, flash);
    brightnessUiDirty = false;
    lastDraw = now;
  }
  for (int i = 0; i < 3; i++) wasValid[i] = valid[i];
}
