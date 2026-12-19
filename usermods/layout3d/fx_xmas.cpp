// Christmas effects for layout3d (cone / spiral aware: they use height h, angle a and radius r).
// Formulas are mirrored in tools/layout3d/preview_effects.py - keep both in sync.
#include "fx_common.h"

namespace layout3d {

static constexpr uint32_t COOL_WHITE = RGBW32(205, 225, 255, 0);
static constexpr uint32_t WARM_WHITE = RGBW32(255, 200, 120, 0);
static constexpr uint32_t GOLD       = RGBW32(255, 165, 30, 0);

// ---------------------------------------------------------------------------------------------
// Xmas Schneefall: flakes fall through the cone; optional snow cover fills the bottom, then resets.
// sliders: speed, density, flake size; check: snow cover
// ---------------------------------------------------------------------------------------------
struct Flake { float x, y, z, v, ph; };
static constexpr unsigned FLAKES_MAX = 40;
struct SnowState { float cover; float hold; Flake f[FLAKES_MAX]; };

static void mode_xmas_snowfall(void) {
  Hdr* h = beginFx(sizeof(SnowState));
  if (!h) { fxFallback(); return; }
  SnowState* s = stateOf<SnowState>(h);
  const float t = h->t;
  const unsigned active = 8 + (unsigned(SEGMENT.intensity) * (FLAKES_MAX - 8)) / 255;
  const float rad = 8.0f + float(SEGMENT.custom1) * 0.05f;
  const bool cover = SEGMENT.check1;
  for (unsigned k = 0; k < active; k++) {
    Flake& f = s->f[k];
    if (SEGENV.call == 0 || f.v <= 0.0f) {             // (re)spawn
      float ang = rndRange(0.0f, 6.2831853f), r = 88.0f * sqrtf(rnd01());
      f.x = 128.0f + r * sinf(ang); f.z = 128.0f + r * cosf(ang);
      f.y = (f.v <= 0.0f && SEGENV.call == 0) ? rndRange(0.0f, 300.0f) : 255.0f + rndRange(0.0f, 60.0f);
      f.v = rndRange(25.0f, 55.0f); f.ph = rndRange(0.0f, 6.28f);
    }
    f.y -= f.v * h->dt;
    f.x += 10.0f * sinf(t * 1.3f + f.ph) * h->dt;
    if (f.y < -15.0f) f.v = 0.0f;                      // respawn next frame
  }
  if (cover) {
    if (s->cover >= 70.0f) { s->hold += h->dt; if (s->hold > 2.5f) { s->cover = 0.0f; s->hold = 0.0f; } }
    else s->cover += 2.5f * h->dt;
  } else { s->cover = 0.0f; s->hold = 0.0f; }
  const uint32_t flick = (uint32_t)(int)(t * 12.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    float best = 0.0f;
    for (unsigned k = 0; k < active; k++) {
      const Flake& f = s->f[k];
      float dx = float(p.x) - f.x, dy = float(p.y) - f.y, dz = float(p.z) - f.z;
      float d2 = dx * dx + dy * dy + dz * dz;
      if (d2 >= rad * rad) continue;
      float b = 1.0f - sqrtf(d2) / rad;
      if (b > best) best = b;
    }
    if (cover && s->cover > 0.0f) {
      float c = clamp01((s->cover - float(p.h)) / 10.0f);
      float g = ((hash32(ph * 7u + flick) & 0x0F) == 0) ? 1.0f : 0.55f;
      if (c * g > best) best = c * g;
    }
    return best > 0.02f ? scaled(COOL_WHITE, best) : 0u;
  });
}
static const char _data_FX_MODE_XMAS_SNOW[] PROGMEM = "Xmas Schneefall@!,Dichte,Flockengroesse,,,Schneedecke;;;12;sx=110,ix=200,c1=110,o1=1";

// ---------------------------------------------------------------------------------------------
// Xmas Zuckerstange: red/white helical stripes rotating around the tree.
// sliders: speed, stripe pairs, twist; check: use segment colours 1/2 instead of red/white
// ---------------------------------------------------------------------------------------------
static void mode_xmas_candycane(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool own = SEGMENT.check1;
  const uint32_t cA = own ? SEGCOLOR(0) : RGBW32(255, 0, 0, 0);
  const uint32_t cB = own ? SEGCOLOR(1) : RGBW32(255, 255, 255, 0);
  const float n2 = 2.0f * float(1 + SEGMENT.intensity / 32);            // stripes (always even -> no seam)
  const float twist = float(SEGMENT.custom1) * (3.0f / 255.0f);         // turns over the full height
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float s = (float(p.a) / 256.0f + float(p.h) / 255.0f * twist - t * 0.12f) * n2;
    return (int(floorf(s)) & 1) ? cB : cA;
  });
}
static const char _data_FX_MODE_XMAS_CANDY[] PROGMEM = "Xmas Zuckerstange@!,Streifen,Windung,,,Eigene Farben;!,!;;12;sx=90,ix=64,c1=128";

// ---------------------------------------------------------------------------------------------
// Xmas Christbaumkugeln: glowing balls grow around random LEDs, hold and fade out, staggered.
// sliders: speed, count, size
// ---------------------------------------------------------------------------------------------
struct Bauble { float x, y, z, age, life, R; uint8_t hue, on; };
static constexpr unsigned BAUBLES_MAX = 12;

static void mode_xmas_baubles(void) {
  Hdr* h = beginFx(sizeof(Bauble) * BAUBLES_MAX);
  if (!h) { fxFallback(); return; }
  Bauble* b = stateOf<Bauble>(h);
  const unsigned active = 2 + (unsigned(SEGMENT.intensity) * (BAUBLES_MAX - 2)) / 255;
  const uint16_t n = count();
  for (unsigned k = 0; k < active; k++) {
    if (b[k].on) {
      b[k].age += h->dt;
      if (b[k].age < b[k].life) continue;
      b[k].on = 0;
    }
    if (n == 0) break;
    // stagger: only start a new one with some probability per frame (about 1 per 0.3 s of scaled time)
    if (SEGENV.call != 0 && rnd01() > h->dt * 3.3f) continue;
    P q = get(hw_random16() % n);
    b[k].x = q.x; b[k].y = q.y; b[k].z = q.z;
    b[k].age = 0.0f; b[k].life = rndRange(2.5f, 5.0f);
    b[k].R = 10.0f + float(SEGMENT.custom1) * 0.05f + rndRange(0.0f, 6.0f);
    b[k].hue = hw_random8(); b[k].on = 1;
    if (SEGENV.call == 0) b[k].age = rndRange(0.0f, b[k].life * 0.6f);
  }
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float best = 0.0f; uint8_t hue = 0;
    for (unsigned k = 0; k < active; k++) {
      if (!b[k].on) continue;
      float q = b[k].age / b[k].life;                                     // 0..1
      float grow = clamp01(q / 0.3f);
      float R = b[k].R * sqrtf(grow);
      float fade = q < 0.7f ? 1.0f : clamp01((1.0f - q) / 0.3f);
      float dx = float(p.x) - b[k].x, dy = float(p.y) - b[k].y, dz = float(p.z) - b[k].z;
      float d2 = dx * dx + dy * dy + dz * dz;
      if (d2 >= R * R) continue;
      float v = (1.0f - 0.6f * sqrtf(d2) / R) * fade;
      if (v > best) { best = v; hue = b[k].hue + (uint8_t)(int)(sqrtf(d2) * 2.0f); }
    }
    uint32_t bg = RGBW32(0, 10, 2, 0);                                  // faint tree green
    return best > 0.02f ? color_add(bg, palCol(hue, toU8(best * 255.0f))) : bg;
  });
}
static const char _data_FX_MODE_XMAS_BAUBLES[] PROGMEM = "Xmas Christbaumkugeln@!,Anzahl,Groesse;!,!;!;12;sx=100,ix=128,c1=128,pal=48";

// ---------------------------------------------------------------------------------------------
// Xmas Stern von Bethlehem: pulsing golden star on top, rays running down at random angles and
// an occasional shooting star on a straight 3D line. sliders: speed, shooting star rate, rest brightness
// ---------------------------------------------------------------------------------------------
struct Ray { float born, life; uint8_t a; };
struct Star { float u, dur; float sx, sy, sz, dx, dy, dz, len; uint8_t on; float nextAt; };
struct BethState { Ray ray[4]; Star star; };
static constexpr float STAR_TOP = 224.0f;      // top 12 % of the height

static void mode_xmas_star(void) {
  Hdr* h = beginFx(sizeof(BethState));
  if (!h) { fxFallback(); return; }
  BethState* s = stateOf<BethState>(h);
  const float t = h->t;
  if (SEGENV.call == 0) {
    for (unsigned k = 0; k < 4; k++) { s->ray[k].born = -float(k) * 0.8f; s->ray[k].life = rndRange(1.8f, 3.2f); s->ray[k].a = hw_random8(); }
    s->star.nextAt = 1.5f;
  }
  for (auto& r : s->ray) if (t - r.born > r.life) { r.born = t; r.life = rndRange(1.8f, 3.2f); r.a = hw_random8(); }
  Star& st = s->star;
  if (!st.on && t >= st.nextAt) {
    float a1 = rndRange(0.0f, 6.2831853f), a2 = a1 + rndRange(2.4f, 3.9f);
    st.sx = 128.0f + 110.0f * cosf(a1); st.sy = rndRange(215.0f, 255.0f); st.sz = 128.0f + 110.0f * sinf(a1);
    float ex = 128.0f + 100.0f * cosf(a2), ey = rndRange(60.0f, 130.0f), ez = 128.0f + 100.0f * sinf(a2);
    st.dx = ex - st.sx; st.dy = ey - st.sy; st.dz = ez - st.sz;
    st.len = sqrtf(st.dx * st.dx + st.dy * st.dy + st.dz * st.dz);
    st.dx /= st.len; st.dy /= st.len; st.dz /= st.len;
    st.u = 0.0f; st.dur = 1.4f; st.on = 1;
  }
  float hx = 0, hy = 0, hz = 0;
  if (st.on) {
    st.u += h->dt / st.dur;
    if (st.u >= 1.0f) { st.on = 0; st.nextAt = t + rndRange(0.6f, 1.4f) * (16.0f - float(SEGMENT.intensity) * (13.0f / 255.0f)); }
    hx = st.sx + st.dx * st.len * st.u; hy = st.sy + st.dy * st.len * st.u; hz = st.sz + st.dz * st.len * st.u;
  }
  const uint32_t rest = scaled(RGBW32(20, 30, 90, 0), float(SEGMENT.custom1) / 255.0f);
  const uint32_t flick = (uint32_t)(int)(t * 10.0f);
  const float pulse = 0.65f + 0.35f * sinf(t * 2.4f);
  const uint8_t goldMix = (uint8_t)(128 + 127 * sinf(t * 1.1f));
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    uint32_t col = rest;
    if (float(p.h) >= STAR_TOP) {
      float b = pulse * (0.85f + 0.15f * float(hash32(ph + flick * 31u) & 0xFF) / 255.0f);
      return scaled(color_blend(WARM_WHITE, GOLD, goldMix), b);
    }
    for (const auto& r : s->ray) {
      float q = (t - r.born) / r.life;
      if (q < 0.0f || q > 1.0f) continue;
      float L = 150.0f * clamp01(q * 2.0f);
      float d = STAR_TOP - float(p.h);
      int da = angDiff(p.a, r.a);
      if (L < 1.0f || d > L || da >= 10) continue;
      float b = sinf(3.14159265f * q) * (1.0f - d / L) * (1.0f - float(da) / 10.0f);
      col = color_add(col, scaled(RGBW32(255, 200, 100, 0), b));
    }
    if (st.on) {
      float vx = float(p.x) - hx, vy = float(p.y) - hy, vz = float(p.z) - hz;
      float along = -(vx * st.dx + vy * st.dy + vz * st.dz);          // distance behind the head
      float perp2 = vx * vx + vy * vy + vz * vz - along * along;
      if (along > -8.0f && along < 80.0f && perp2 < 144.0f) {
        float a = along < 0.0f ? 1.0f : 1.0f - along / 80.0f;
        float b = a * sqrtf(a) * (1.0f - sqrtf(perp2 > 0 ? perp2 : 0.0f) / 12.0f);
        col = color_add(col, scaled(COOL_WHITE, b));
      }
    }
    return col;
  });
}
static const char _data_FX_MODE_XMAS_STAR[] PROGMEM = "Xmas Stern von Bethlehem@!,Sternschnuppen,Rest-Helligkeit;;;12;sx=100,ix=140,c1=80";

// ---------------------------------------------------------------------------------------------
// Xmas Goldgirlande: 1-3 golden helical bands climbing the tree, glitter on the bands.
// sliders: speed, band width, bands, glitter
// ---------------------------------------------------------------------------------------------
static void mode_xmas_garland(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const unsigned nb = 1 + SEGMENT.custom1 / 86;                           // 1..3
  const float wd = 6.0f + float(SEGMENT.intensity) * 0.25f;               // half width in phase units (of 256)
  const unsigned glitter = SEGMENT.custom2;
  const uint32_t flick = (uint32_t)(int)(t * 20.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    float u = float(p.a) + float(p.h) * 1.5f;
    float best = 0.0f;
    for (unsigned b = 0; b < nb; b++) {
      float c = t * 40.0f + float(b) * 256.0f / float(nb);
      float d = fabsf(fmodf(u - c + 128.0f + 4096.0f, 256.0f) - 128.0f);
      if (d < wd) { float v = 1.0f - d / wd; v *= sqrtf(v); if (v > best) best = v; }
    }
    if (best <= 0.0f) return 0;
    uint32_t col = scaled(GOLD, best);
    if ((hash32(ph * 7u + flick) & 0xFF) < glitter) col = color_blend(col, RGBW32(255, 235, 170, 0), 200);
    return col;
  });
}
static const char _data_FX_MODE_XMAS_GARLAND[] PROGMEM = "Xmas Goldgirlande@!,Breite,Baender,Glitzer;;;12;sx=80,ix=60,c1=100,c2=110";

// ---------------------------------------------------------------------------------------------
// Xmas Leuchtturm: warm light beam rotating around the trunk over a dim palette background.
// sliders: speed, beam width, background; check: double beam
// ---------------------------------------------------------------------------------------------
static void mode_xmas_lighthouse(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float theta = h->t * 42.0f;                                       // 256 units / 6 s at normal speed
  const float wid = 6.0f + float(SEGMENT.intensity) / 6.0f;
  const bool dbl = SEGMENT.check1;
  const uint8_t bg = SEGMENT.custom1;
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    uint32_t col = palCol(p.h, bg);
    float d1 = fabsf(fmodf(float(p.a) - theta + 128.0f + 4096.0f, 256.0f) - 128.0f);
    float d = d1;
    if (dbl) { float d2 = fabsf(fmodf(float(p.a) - theta + 256.0f + 4096.0f, 256.0f) - 128.0f); if (d2 < d) d = d2; }
    // note: second beam is 128 units (180 degrees) behind the first one
    if (d < wid) { float v = 1.0f - d / wid; col = color_add(col, scaled(WARM_WHITE, v * v)); }
    return col;
  });
}
static const char _data_FX_MODE_XMAS_LIGHTHOUSE[] PROGMEM = "Xmas Leuchtturm@!,Strahlbreite,Hintergrund,,,Doppelstrahl;!;!;12;sx=90,ix=90,c1=40,pal=10";

// ---------------------------------------------------------------------------------------------
// Xmas Kerzenschein: warm flicker per LED (noise) plus a gust wave travelling across x.
// sliders: speed, gust strength, flicker
// ---------------------------------------------------------------------------------------------
static void mode_xmas_candle(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const float G = float(SEGMENT.intensity) / 255.0f;
  const float F = float(SEGMENT.custom1) / 255.0f;
  const uint16_t tt = (uint16_t)(int)(t * 400.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    float n = clamp01((float(perlin8((uint16_t)(ph * 53u), tt)) - 64.0f) / 128.0f);
    float g = 0.5f + 0.5f * sinf(float(p.x) / 255.0f * 6.2831853f * 1.2f - t * 1.5f);
    float b = (1.0f - F * (1.0f - n) * (1.0f + 2.0f * G * g)) * (1.0f - 0.4f * G * g);
    b = clamp01(b);
    return scaled(RGBW32(255, toU8(100.0f + 50.0f * n), toU8(15.0f + 20.0f * n), 0), b);
  });
}
static const char _data_FX_MODE_XMAS_CANDLE[] PROGMEM = "Xmas Kerzenschein@!,Windboeen,Flackern;;;12;sx=100,ix=100,c1=110";

// ---------------------------------------------------------------------------------------------
// Xmas Schneekugel: white points whirl around the trunk (faster near the axis), then settle and fall
// to the bottom, rest, repeat. Stateless (positions are computed from a per-cycle hash).
// sliders: speed, flakes, whirl duration
// ---------------------------------------------------------------------------------------------
static constexpr unsigned GLOBE_MAX = 48;
static constexpr float GLOBE_SETTLE = 6.0f, GLOBE_REST = 2.0f;

static void mode_xmas_snowglobe(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const unsigned np = 10 + (unsigned(SEGMENT.intensity) * (GLOBE_MAX - 10)) / 255;
  const float Tw = 5.0f + float(SEGMENT.custom1) / 25.0f;
  const float Tc = Tw + GLOBE_SETTLE + GLOBE_REST;
  const uint32_t cyc = (uint32_t)(t / Tc);
  const float tau = t - float(cyc) * Tc;
  struct G { float x, y, z; };
  G pts[GLOBE_MAX];
  for (unsigned k = 0; k < np; k++) {
    uint32_t hs = hash32(k * 977u + cyc * 131u + 17u);
    float y0 = 20.0f + float(hs & 0xFF) * (200.0f / 255.0f);
    float rmax = fmaxf(10.0f, 80.0f * powf(1.0f - y0 / 255.0f, 0.8f));
    float r = rmax * sqrtf(float((hs >> 8) & 0xFF) / 255.0f);
    float a0 = float((hs >> 16) & 0xFF) * (6.2831853f / 256.0f);
    float w = 2.0f * (30.0f / (r + 10.0f) + 0.5f);
    float floorY = 5.0f + float((hs >> 24) & 0xFF) * (25.0f / 255.0f);
    float ang, y;
    float yw = y0 + 20.0f * sinf(tau * 0.9f + float(k));
    if (tau < Tw) { ang = a0 + w * tau; y = yw; }
    else {
      float ts = tau - Tw; if (ts > GLOBE_SETTLE) ts = GLOBE_SETTLE;
      float ywEnd = y0 + 20.0f * sinf(Tw * 0.9f + float(k));
      ang = a0 + w * Tw + w * 2.0f * (1.0f - expf(-ts / 2.0f));
      y = ywEnd - 14.0f * ts * ts;
      if (y < floorY) y = floorY;
    }
    pts[k] = { 128.0f + r * sinf(ang), y, 128.0f + r * cosf(ang) };
  }
  const float rad = 13.0f;
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float best = 0.0f;
    for (unsigned k = 0; k < np; k++) {
      float dx = float(p.x) - pts[k].x, dy = float(p.y) - pts[k].y, dz = float(p.z) - pts[k].z;
      float d2 = dx * dx + dy * dy + dz * dz;
      if (d2 >= rad * rad) continue;
      float b = 1.0f - sqrtf(d2) / rad;
      if (b > best) best = b;
    }
    return best > 0.02f ? scaled(COOL_WHITE, best) : 0u;
  });
}
static const char _data_FX_MODE_XMAS_SNOWGLOBE[] PROGMEM = "Xmas Schneekugel@!,Flocken,Wirbeldauer;;;12;sx=100,ix=160,c1=100";

// ---------------------------------------------------------------------------------------------
// Xmas Baum schmuecken: coloured rings (by height) are added from the bottom, each sweeping around
// the trunk and staying; when the tree is full it twinkles, fades out and starts over.
// sliders: speed, rings, twinkle
// ---------------------------------------------------------------------------------------------
static void mode_xmas_decorate(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const unsigned nr = 6 + SEGMENT.intensity / 16;                          // 6..21 rings
  const float dRing = 1.2f, sweep = 0.8f, Ttw = 4.0f, Tclr = 1.2f, Tblank = 0.5f;
  const float Tadd = float(nr) * dRing;
  const float Tc = Tadd + Ttw + Tclr + Tblank;
  const float tau = fmodf(t, Tc);
  const unsigned twinkle = SEGMENT.custom1;
  const uint32_t flick = (uint32_t)(int)(t * 10.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    unsigned k = (unsigned(p.h) * nr) >> 8;
    float tk = float(k) * dRing;
    float prog = clamp01((tau - tk) / sweep);
    if (prog <= 0.0f) return 0;
    float aN = float(p.a);
    if (aN >= prog * 256.0f && prog < 1.0f) return 0;
    uint32_t col = palCol((uint8_t)((k * 255u) / nr));
    if (prog < 1.0f && aN > prog * 256.0f - 24.0f) col = color_blend(col, RGBW32(255, 255, 255, 0), 200);   // bright sweep head
    if (tau >= Tadd + Ttw) {                                                   // fade out
      float f = 1.0f - clamp01((tau - Tadd - Ttw) / Tclr);
      return scaled(col, f);
    }
    if (tau >= Tadd && (hash32(ph * 13u + flick) & 0xFF) < twinkle / 4) return RGBW32(255, 255, 255, 0);
    return col;
  });
}
static const char _data_FX_MODE_XMAS_DECORATE[] PROGMEM = "Xmas Baum schmuecken@!,Ringe,Funkeln;!;!;12;sx=110,ix=96,c1=128,pal=48";

// ---------------------------------------------------------------------------------------------
void registerEffectsXmas() {
  strip.addEffect(255, &mode_xmas_snowfall,   _data_FX_MODE_XMAS_SNOW);
  strip.addEffect(255, &mode_xmas_candycane,  _data_FX_MODE_XMAS_CANDY);
  strip.addEffect(255, &mode_xmas_baubles,    _data_FX_MODE_XMAS_BAUBLES);
  strip.addEffect(255, &mode_xmas_star,       _data_FX_MODE_XMAS_STAR);
  strip.addEffect(255, &mode_xmas_garland,    _data_FX_MODE_XMAS_GARLAND);
  strip.addEffect(255, &mode_xmas_lighthouse, _data_FX_MODE_XMAS_LIGHTHOUSE);
  strip.addEffect(255, &mode_xmas_candle,     _data_FX_MODE_XMAS_CANDLE);
  strip.addEffect(255, &mode_xmas_snowglobe,  _data_FX_MODE_XMAS_SNOWGLOBE);
  strip.addEffect(255, &mode_xmas_decorate,   _data_FX_MODE_XMAS_DECORATE);
}

} // namespace layout3d
