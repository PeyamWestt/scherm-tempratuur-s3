// dials_ui.h - three-temperature round dashboard for a 466 x 466 panel (no hardware in here).
//   Top: coolant   Left: engine oil   Right: gearbox oil
// uiStatic()  draws the fixed art once into the background cache.
// uiFrame()   copies the cache and draws the moving parts (fills, needles, numbers).
#pragma once
#include <stdint.h>
#include <stdio.h>
#include <string.h>
constexpr int UI_W = 466, UI_H = 466;
extern uint16_t *fbPtr;            // canvas framebuffer
extern uint16_t *bgPtr;            // cached background
#include "kcp_aafonts.h"
#include "kcp_aa.h"

constexpr uint16_t C565(uint8_t r, uint8_t g, uint8_t b) { return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3); }
constexpr uint16_t U_BLACK = C565(0, 0, 0), U_WHITE = C565(244, 244, 244), U_GREY = C565(150, 150, 150), U_DIM = C565(70, 70, 70);
constexpr uint16_t U_BLUE = C565(90, 190, 240), U_ORANGE = C565(255, 165, 30), U_RED = C565(240, 50, 40);
constexpr uint16_t U_RED_HI = C565(255, 40, 30);

// --- scale ------------------------------------------------------------------------------------
constexpr float T_LO = 40, T_HI = 140, T_COLD = 60, T_CAUTION = 100, T_RED = 110;   // same limits as before
// dial 0 = engine oil (left), 1 = gearbox oil (right), 2 = coolant (top)
constexpr float A_COLD[3] = { 210, 150, -60 };          // clock angle of the 40 degree end
constexpr float A_HOT[3]  = { 290,  70,  60 };          // clock angle of the 140 degree end
constexpr const char *LABEL[3] = { "ENGINE OIL", "GEARBOX", "COOLANT" };
constexpr float R_FILL0 = 184, R_FILL1 = 199, R_ZONE0 = 203, R_ZONE1 = 210, R_TICK0 = 214, R_TICK1 = 220;

static inline float tFrac(float t) { t = (t - T_LO) / (T_HI - T_LO); return t < 0 ? 0 : (t > 1 ? 1 : t); }
static inline float tAngle(int d, float t) { return A_COLD[d] + (A_HOT[d] - A_COLD[d]) * tFrac(t); }
static uint16_t tColour(float t) {
  if (t >= T_RED) return U_RED_HI;
  if (t >= T_CAUTION) return U_ORANGE;
  if (t < T_COLD) return U_BLUE;
  return U_WHITE;
}
static inline void pol(float cx, float cy, float r, float a, float &x, float &y) {
  x = cx + r * sinf(a * 0.0174533f); y = cy - r * cosf(a * 0.0174533f);
}
// arc between two temperatures on dial d
static void tArc(float cx, float cy, int d, float r0, float r1, float t0, float t1, uint16_t c) {
  float a = tAngle(d, t0), b = tAngle(d, t1);
  if (a > b) { const float s = a; a = b; b = s; }
  aaArc(cx, cy, r0, r1, a, b, c);
}

// --- icons (all anti-aliased) -----------------------------------------------------------------
static void iconThermo(float x, float y, uint16_t c) {            // thermometer
  aaPill(x, y - 9, 8, 30, 4, c, false, 0);
  aaDisc(x, y + 11, 8.5f, c);
  for (int i = 0; i < 3; ++i) aaLine(x + 8, y - 17 + i * 7, x + 14, y - 17 + i * 7, 1.8f, c);
}
static void iconWaves(float x, float y, uint16_t c) {
  for (int row = 0; row < 2; ++row) {
    float px = x - 17, py = y + row * 8;
    for (int i = 1; i <= 12; ++i) {
      const float nx = x - 17 + i * 34.0f / 12, ny = y + row * 8 + 2.6f * sinf(i * 6.2832f / 6.0f);
      aaLine(px, py, nx, ny, 2.2f, c); px = nx; py = ny;
    }
  }
}
static void iconOil(float x, float y, uint16_t c) {               // oil can with a drop
  const float bx[4] = { x - 17, x + 9, x + 12, x - 14 }, by[4] = { y + 2, y + 2, y + 17, y + 17 };
  aaPoly(bx, by, 4, c);
  aaLine(x + 8, y + 4, x + 21, y - 6, 3.2f, c);
  aaLine(x - 14, y - 3, x - 4, y - 3, 3.0f, c);
  aaDisc(x + 24, y + 2, 2.6f, c);
  aaPill(x - 3, y - 12, 4, 14, 2, c, false, 0);                   // small dip-stick
}
static void iconGear(float x, float y, uint16_t c) {              // gearbox cog
  for (int i = 0; i < 8; ++i) { float x0, y0, x1, y1; pol(x, y, 9, i * 45.0f, x0, y0); pol(x, y, 20, i * 45.0f, x1, y1); aaLine(x0, y0, x1, y1, 7.0f, c); }
  aaDisc(x, y, 15, c);
  aaDisc(x, y, 9, U_BLACK);
  aaPill(x, y - 1, 3.4f, 10, 1.7f, c, false, 0);
  aaDisc(x, y + 5.5f, 3.4f, c);
}

// --- static art -------------------------------------------------------------------------------
static void uiStatic(int ox, int oy) {
  for (int i = 0; i < UI_W * UI_H; ++i) fbPtr[i] = U_BLACK;
  const float cx = 233.0f + ox, cy = 233.0f + oy;
  aaCircleLine(cx, cy, 228.5f, 1.2f, C565(34, 34, 34));
  const uint16_t zCold = C565(46, 110, 150), zNorm = C565(40, 40, 40), zCaut = C565(120, 78, 10), zRed = C565(120, 22, 18);
  for (int d = 0; d < 3; ++d) {
    // zone strip (outside) + dark track (inside) so the fill always has a clean groove
    tArc(cx, cy, d, R_FILL0, R_FILL1, T_LO, T_HI, C565(22, 22, 22));
    tArc(cx, cy, d, R_ZONE0, R_ZONE1, T_LO, T_COLD, zCold);
    tArc(cx, cy, d, R_ZONE0, R_ZONE1, T_COLD, T_CAUTION, zNorm);
    tArc(cx, cy, d, R_ZONE0, R_ZONE1, T_CAUTION, T_RED, zCaut);
    tArc(cx, cy, d, R_ZONE0, R_ZONE1, T_RED, T_HI, zRed);
    for (int t = (int)T_LO; t <= (int)T_HI; t += 10) {            // ticks outside the zone strip
      const bool edge = (t == (int)T_COLD || t == (int)T_CAUTION || t == (int)T_RED);
      float x0, y0, x1, y1; const float a = tAngle(d, (float)t);
      pol(cx, cy, R_TICK0, a, x0, y0); pol(cx, cy, edge ? R_TICK1 + 3 : R_TICK1, a, x1, y1);
      aaLine(x0, y0, x1, y1, edge ? 2.4f : 1.6f, edge ? (t >= (int)T_RED ? U_RED : t >= (int)T_CAUTION ? U_ORANGE : U_BLUE) : C565(110, 110, 110));
    }
  }
  // fixed icons + labels + dividers
  iconThermo(cx - 70, cy - 98, U_WHITE); iconWaves(cx - 70, cy - 70, U_WHITE);
  aaText(F_LBL, LABEL[2], (int)cx - aaTextW(F_LBL, LABEL[2]) / 2, (int)cy - 34, U_GREY);
  aaLine(cx - 78, cy - 20, cx + 78, cy - 20, 1.2f, C565(48, 48, 48));
  iconOil(cx - 93, cy + 40, U_WHITE);   aaText(F_LBL, LABEL[0], (int)cx - 93 - aaTextW(F_LBL, LABEL[0]) / 2, (int)cy + 128, U_GREY);
  iconGear(cx + 93, cy + 40, U_WHITE);  aaText(F_LBL, LABEL[1], (int)cx + 93 - aaTextW(F_LBL, LABEL[1]) / 2, (int)cy + 128, U_GREY);
  aaLine(cx, cy + 22, cx, cy + 136, 1.2f, C565(48, 48, 48));
  memcpy(bgPtr, fbPtr, (size_t)UI_W * UI_H * 2);
}

// --- moving parts -----------------------------------------------------------------------------
static void drawValue(const AAFont &f, bool valid, float v, int cx, int cy, uint16_t colour) {
  char b[8];
  if (valid) snprintf(b, sizeof b, "%d^", (int)(v + 0.5f)); else strcpy(b, "--");
  aaTextC(f, b, cx, cy, valid ? colour : U_DIM);
}
static void uiFrame(const bool valid[3], const float val[3], bool live, int ox, int oy) {
  memcpy(fbPtr, bgPtr, (size_t)UI_W * UI_H * 2);
  const float cx = 233.0f + ox, cy = 233.0f + oy;
  for (int d = 0; d < 3; ++d) {
    if (!valid[d]) continue;
    const uint16_t c = tColour(val[d]);
    tArc(cx, cy, d, R_FILL0, R_FILL1, T_LO, val[d], c);
    float x0, y0, x1, y1; const float a = tAngle(d, val[d]);                 // needle across the band
    pol(cx, cy, R_FILL0 - 5, a, x0, y0); pol(cx, cy, R_TICK0 - 1, a, x1, y1);
    aaLine(x0, y0, x1, y1, 6.5f, U_BLACK);
    aaLine(x0, y0, x1, y1, 3.2f, U_WHITE);
  }
  // numbers: coolant big at the top (icon sits left of it), oil and gearbox below
  { char b[8]; if (valid[2]) snprintf(b, sizeof b, "%d^", (int)(val[2] + 0.5f)); else strcpy(b, "--");
    aaText(F_BIG, b, (int)cx - 48, (int)cy - 98 + F_BIG.capH / 2, valid[2] ? tColour(val[2]) : U_DIM); }
  drawValue(F_MED, valid[0], val[0], (int)cx - 93, (int)cy + 85, tColour(val[0]));
  drawValue(F_MED, valid[1], val[1], (int)cx + 93, (int)cy + 85, tColour(val[1]));
  if (!live && !valid[2]) aaTextC(F_LBL, "NO CAN", (int)cx, (int)cy + 172, U_RED);
}

// --- full-screen warning ----------------------------------------------------------------------
static void uiStop(const char *what, float temp, bool flash) {
  const uint16_t bg = flash ? C565(150, 0, 0) : U_RED_HI;
  for (int i = 0; i < UI_W * UI_H; ++i) fbPtr[i] = bg;
  aaTextC(F_STOP, "STOP!", 233, 150, U_WHITE);
  aaTextC(F_TXT, what, 233, 245, U_WHITE);
  char b[12]; snprintf(b, sizeof b, "%d^", (int)(temp + 0.5f));
  aaTextC(F_BIG, b, 233, 318, U_WHITE);
  aaTextC(F_LBL, "TEMPERATURE CRITICAL", 233, 380, U_WHITE);
}

// --- brightness button + overlay --------------------------------------------------------------
static void uiButton(int x, int y) {
  aaCircleLine(x, y, 16, 1.4f, U_GREY);
  aaDisc(x, y, 4.5f, U_GREY);
  for (int i = 0; i < 8; ++i) { float x0, y0, x1, y1; pol(x, y, 7.5f, i * 45.0f, x0, y0); pol(x, y, 12, i * 45.0f, x1, y1); aaLine(x0, y0, x1, y1, 1.6f, U_GREY); }
}
static void uiBrightness(uint8_t value, int ox, int oy, int sx1, int sx2, int sy) {
  aaPill(233 + ox, 265 + oy, 396, 190, 24, U_BLACK, true, U_WHITE);
  aaTextC(F_TXT, "BRIGHTNESS", 233 + ox, 215 + oy, U_WHITE);
  aaPill((sx1 + sx2) / 2 + ox, sy + oy, sx2 - sx1, 16, 8, C565(120, 120, 120), false, 0);
  const int knob = sx1 + (int)((long)(value - 1) * (sx2 - sx1) / 254);
  if (knob > sx1) aaPill((sx1 + knob) / 2.0f + ox, sy + oy, knob - sx1, 16, 8, U_WHITE, false, 0);
  aaDisc(knob + ox, sy + oy, 16, U_WHITE);
  char b[8]; snprintf(b, sizeof b, "%u^", 0); snprintf(b, sizeof b, "%u%%", (unsigned)((uint16_t)value * 100 / 255));
  aaTextC(F_TXT, b, 233 + ox, 335 + oy, U_WHITE);
}
