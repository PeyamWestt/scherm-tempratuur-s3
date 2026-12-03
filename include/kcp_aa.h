// kcp_aa.h - anti-aliased shapes and text, drawn straight into the canvas framebuffer (fbPtr).
// Needs: constexpr int UI_W, UI_H; extern uint16_t *fbPtr;  and kcp_aafonts.h included before.
#pragma once
#include <math.h>

static inline float aaC01(float v) { return v < 0 ? 0 : (v > 1 ? 1 : v); }

static inline void aaPx(int x, int y, uint16_t c, float a) {
  if (a <= 0.004f || x < 0 || y < 0 || x >= UI_W || y >= UI_H) return;
  uint16_t *p = fbPtr + (size_t)y * UI_W + x;
  if (a >= 0.996f) { *p = c; return; }
  const uint16_t d = *p;
  const int ia = (int)(a * 256.0f);
  int dr = (d >> 11) & 31, dg = (d >> 5) & 63, db = d & 31;
  dr += ((((c >> 11) & 31) - dr) * ia) >> 8;
  dg += ((((c >> 5) & 63) - dg) * ia) >> 8;
  db += (((c & 31) - db) * ia) >> 8;
  *p = (uint16_t)((dr << 11) | (dg << 5) | db);
}
static inline uint16_t aaMix(uint16_t a, uint16_t b, float t) {
  const int ar = (a >> 11) & 31, ag = (a >> 5) & 63, ab = a & 31, br = (b >> 11) & 31, bg = (b >> 5) & 63, bb = b & 31;
  return (uint16_t)(((int)(ar + (br - ar) * t) << 11) | ((int)(ag + (bg - ag) * t) << 5) | (int)(ab + (bb - ab) * t));
}
static void aaDisc(float cx, float cy, float r, uint16_t c) {
  for (int y = (int)floorf(cy - r - 1); y <= (int)ceilf(cy + r + 1); ++y)
    for (int x = (int)floorf(cx - r - 1); x <= (int)ceilf(cx + r + 1); ++x) {
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy;
      aaPx(x, y, c, aaC01(r - sqrtf(dx * dx + dy * dy) + 0.5f));
    }
}
static void aaRing(float cx, float cy, float r1, float r2, uint16_t c) {
  for (int y = (int)floorf(cy - r2 - 1); y <= (int)ceilf(cy + r2 + 1); ++y)
    for (int x = (int)floorf(cx - r2 - 1); x <= (int)ceilf(cx + r2 + 1); ++x) {
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
      aaPx(x, y, c, aaC01((d - r1 < r2 - d ? d - r1 : r2 - d) + 0.5f));
    }
}
static inline void aaCircleLine(float cx, float cy, float r, float w, uint16_t c) { aaRing(cx, cy, r - w / 2, r + w / 2, c); }

// Arc band, clock angles (0 = up, clockwise), a0 < a1, span <= 180 degrees. No atan2: the wedge is
// two half-planes, so the edge distances are exact and it is fast enough to redraw every frame.
static void aaArc(float cx, float cy, float r1, float r2, float a0, float a1, uint16_t c) {
  if (a1 - a0 < 0.05f) return;
  const float k = 0.0174533f;
  const float ux0 = sinf(a0 * k), uy0 = -cosf(a0 * k), ux1 = sinf(a1 * k), uy1 = -cosf(a1 * k);
  float minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
  for (float a = a0; ; a += 6.0f) {
    const float aa = a > a1 ? a1 : a;
    for (int rr = 0; rr < 2; ++rr) {
      const float r = rr ? r2 : r1, x = cx + r * sinf(aa * k), y = cy - r * cosf(aa * k);
      if (x < minx) minx = x; if (x > maxx) maxx = x; if (y < miny) miny = y; if (y > maxy) maxy = y;
    }
    if (a >= a1) break;
  }
  for (int y = (int)floorf(miny - 2); y <= (int)ceilf(maxy + 2); ++y)
    for (int x = (int)floorf(minx - 2); x <= (int)ceilf(maxx + 2); ++x) {
      const float dx = x + 0.5f - cx, dy = y + 0.5f - cy, d = sqrtf(dx * dx + dy * dy);
      const float cr = aaC01((d - r1 < r2 - d ? d - r1 : r2 - d) + 0.5f);
      if (cr <= 0.004f) continue;
      const float e0 = ux0 * dy - uy0 * dx, e1 = dx * uy1 - dy * ux1;           // signed distances to the two edges
      aaPx(x, y, c, cr * aaC01((e0 < e1 ? e0 : e1) + 0.5f));
    }
}
static void aaPoly(const float *px, const float *py, int n, uint16_t c) {
  float area = 0, minx = 1e9f, maxx = -1e9f, miny = 1e9f, maxy = -1e9f;
  for (int i = 0; i < n; ++i) {
    const int j = (i + 1) % n;
    area += px[i] * py[j] - px[j] * py[i];
    if (px[i] < minx) minx = px[i]; if (px[i] > maxx) maxx = px[i];
    if (py[i] < miny) miny = py[i]; if (py[i] > maxy) maxy = py[i];
  }
  if (fabsf(area) < 0.01f) return;
  const float sg = area > 0 ? 1.0f : -1.0f;
  float ex[8], ey[8], inv[8];
  for (int i = 0; i < n; ++i) {
    const int j = (i + 1) % n;
    ex[i] = px[j] - px[i]; ey[i] = py[j] - py[i];
    const float l = sqrtf(ex[i] * ex[i] + ey[i] * ey[i]);
    inv[i] = l > 1e-4f ? sg / l : 0;
  }
  for (int y = (int)floorf(miny - 1); y <= (int)ceilf(maxy + 1); ++y)
    for (int x = (int)floorf(minx - 1); x <= (int)ceilf(maxx + 1); ++x) {
      const float fx = x + 0.5f, fy = y + 0.5f;
      float m = 1e9f;
      for (int i = 0; i < n; ++i) { const float dd = (ex[i] * (fy - py[i]) - ey[i] * (fx - px[i])) * inv[i]; if (dd < m) m = dd; }
      aaPx(x, y, c, aaC01(m + 0.5f));
    }
}
static void aaLine(float x0, float y0, float x1, float y1, float w, uint16_t c) {
  const float dx = x1 - x0, dy = y1 - y0, L = sqrtf(dx * dx + dy * dy);
  if (L < 0.01f) return;
  const float nx = -dy / L * w * 0.5f, ny = dx / L * w * 0.5f;
  const float X[4] = { x0 + nx, x1 + nx, x1 - nx, x0 - nx }, Y[4] = { y0 + ny, y1 + ny, y1 - ny, y0 - ny };
  aaPoly(X, Y, 4, c);
}
static void aaPill(float cx, float cy, float w, float h, float r, uint16_t fill, bool border, uint16_t bc) {
  const float hx = w / 2 - r, hy = h / 2 - r;
  for (int y = (int)floorf(cy - h / 2 - 2); y <= (int)ceilf(cy + h / 2 + 2); ++y)
    for (int x = (int)floorf(cx - w / 2 - 2); x <= (int)ceilf(cx + w / 2 + 2); ++x) {
      const float qx = fabsf(x + 0.5f - cx) - hx, qy = fabsf(y + 0.5f - cy) - hy;
      const float ox = qx > 0 ? qx : 0, oy = qy > 0 ? qy : 0;
      const float d = sqrtf(ox * ox + oy * oy) + (qx > qy ? (qx < 0 ? qx : 0) : (qy < 0 ? qy : 0)) - r;
      aaPx(x, y, fill, aaC01(0.5f - d));
      if (border) aaPx(x, y, bc, aaC01(1.1f - fabsf(d + 0.6f)));
    }
}

// ---- anti-aliased text -----------------------------------------------------------------------
static inline const AAGlyph *aaG(const AAFont &f, char ch) {
  const uint8_t u = (uint8_t)ch;
  return (u < f.first || u > f.last) ? nullptr : &f.g[u - f.first];
}
static int aaTextW(const AAFont &f, const char *s) {
  int w = 0; for (; *s; ++s) { const AAGlyph *g = aaG(f, *s); if (g) w += g->adv; } return w;
}
// x = left edge, base = baseline
static void aaText(const AAFont &f, const char *s, int x, int base, uint16_t c) {
  for (; *s; ++s) {
    const AAGlyph *g = aaG(f, *s);
    if (!g) continue;
    const uint8_t *a = f.alpha + g->off;
    for (int yy = 0; yy < g->h; ++yy)
      for (int xx = 0; xx < g->w; ++xx) {
        const uint8_t v = a[yy * g->w + xx];
        if (v) aaPx(x + g->xo + xx, base + g->yo + yy, c, aaC01(v * (1.12f / 255.0f)));
      }
    x += g->adv;
  }
}
// centred horizontally on cx; vertically the digit height is centred on cy
static void aaTextC(const AAFont &f, const char *s, int cx, int cy, uint16_t c) {
  aaText(f, s, cx - aaTextW(f, s) / 2, cy + f.capH / 2, c);
}
