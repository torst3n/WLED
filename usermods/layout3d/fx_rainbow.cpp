// Rainbow effects for layout3d ("Regenbogen ...") and the "Xmas Candy Stick".
// Formulas are mirrored in tools/layout3d/preview_effects.py - keep both in sync.
// Hues are a true HSV rainbow (not the segment palette) unless the "Palette" check is set. All hue/phase
// drifts run an integer number of cycles per T_WRAP so the hourly wrap of the effect clock is invisible.
#include "fx_common.h"

namespace layout3d {

static constexpr float RB_TWO_PI = 6.2831853f;

// Fully saturated rainbow, hue 0..256 (wraps, red at 0), brightness 0..1. Same maths as the Python preview.
static inline uint32_t rainbow(float hue, float bri) {
  float x = wrap256(hue) * (6.0f / 256.0f);
  float r = clamp01(fabsf(x - 3.0f) - 1.0f);
  float g = clamp01(2.0f - fabsf(x - 2.0f));
  float b = clamp01(2.0f - fabsf(x - 4.0f));
  return RGBW32(toU8(r * bri * 255.0f), toU8(g * bri * 255.0f), toU8(b * bri * 255.0f), 0);
}
// rainbow hue, or the segment palette at the same position
static inline uint32_t rbCol(bool usePal, float hue, float bri = 1.0f) {
  if (usePal) return palColWrap((uint8_t)(int)wrap256(hue), toU8(bri * 255.0f));
  return rainbow(hue, bri);
}
static inline float sstep(float e0, float e1, float x) {
  float u = clamp01((x - e0) / (e1 - e0));
  return u * u * (3.0f - 2.0f * u);
}

// ---------------------------------------------------------------------------------------------
// Regenbogen Aufsteigend: horizontal rainbow bands rising up the tree (1 cycle per ~12 s).
// sliders: speed, band stretch (cycles over the height); check: palette
// ---------------------------------------------------------------------------------------------
static void mode_rb_rise(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool usePal = SEGMENT.check1;
  const float cycles = 0.5f + float(SEGMENT.intensity) * (1.0f / 128.0f);        // rainbows over the height
  const float s = cycles * (256.0f / 255.0f);
  const float drift = t * (256.0f * 300.0f / 3600.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    return rbCol(usePal, float(p.h) * s - drift);
  });
}
static const char _data_FX_MODE_RB_RISE[] PROGMEM = "Regenbogen Aufsteigend@!,Streckung,,,,Palette;;!;12;sx=127,ix=128,pal=11,o1=0";

// ---------------------------------------------------------------------------------------------
// Regenbogen Spirale: hue = angle*repetitions + height*twist, rotating (1 cycle per 15 s).
// sliders: speed, twist (turns over the height), repetitions (1..5); check: palette
// ---------------------------------------------------------------------------------------------
static void mode_rb_spiral(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool usePal = SEGMENT.check1;
  const float turns = float(SEGMENT.intensity) * (3.0f / 255.0f);
  const float reps = float(1 + SEGMENT.custom1 / 52);                             // integer: no seam
  const float rot = t * (256.0f * 240.0f / 3600.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    return rbCol(usePal, float(p.a) * reps + float(p.h) * (turns * 256.0f / 255.0f) - rot);
  });
}
static const char _data_FX_MODE_RB_SPIRAL[] PROGMEM = "Regenbogen Spirale@!,Windung,Wiederholungen,,,Palette;;!;12;sx=127,ix=85,c1=0,pal=11,o1=0";

// ---------------------------------------------------------------------------------------------
// Regenbogen Kugelwellen: rainbow spheres expanding from a slowly wandering centre inside the tree.
// sliders: speed, ring spacing (distance per rainbow); check: palette
// ---------------------------------------------------------------------------------------------
static void mode_rb_spheres(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool usePal = SEGMENT.check1;
  const float spacing = 40.0f + float(SEGMENT.intensity) * 0.5f;                  // layout units per rainbow
  const float k = 256.0f / spacing;
  const float cx = 128.0f + 35.0f * sinf(RB_TWO_PI * t * (1.0f / 60.0f));         // periods 60/90/72 s divide T_WRAP
  const float cz = 128.0f + 35.0f * cosf(RB_TWO_PI * t * (1.0f / 90.0f));
  const float cy = 110.0f + 50.0f * sinf(RB_TWO_PI * t * (1.0f / 72.0f));
  const float drift = t * (256.0f * 480.0f / 3600.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float dx = float(p.x) - cx, dy = float(p.y) - cy, dz = float(p.z) - cz;
    float d = sqrtf(dx * dx + dy * dy + dz * dz);
    return rbCol(usePal, d * k - drift);
  });
}
static const char _data_FX_MODE_RB_SPHERES[] PROGMEM = "Regenbogen Kugelwellen@!,Ringabstand,,,,Palette;;!;12;sx=127,ix=128,pal=11,o1=0";

// ---------------------------------------------------------------------------------------------
// Regenbogen Drehscheibe: rainbow along a horizontal direction that rotates around the trunk (1 turn per 30 s),
// plus a slow height tilt (80 s period) so the plane nods up and down.
// sliders: speed, stretch (length of one rainbow); check: palette
// ---------------------------------------------------------------------------------------------
static void mode_rb_plane(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool usePal = SEGMENT.check1;
  const float len = 80.0f + float(SEGMENT.intensity);                              // units per rainbow
  const float k = 256.0f / len;
  const float th = RB_TWO_PI * t * (1.0f / 30.0f);
  const float cs = cosf(th), sn = sinf(th);
  const float tilt = 0.5f * sinf(RB_TWO_PI * t * (1.0f / 80.0f));
  const float drift = t * (256.0f * 60.0f / 3600.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float u = (float(p.x) - 128.0f) * cs + (float(p.z) - 128.0f) * sn + (float(p.h) - 128.0f) * tilt;
    return rbCol(usePal, u * k - drift);
  });
}
static const char _data_FX_MODE_RB_PLANE[] PROGMEM = "Regenbogen Drehscheibe@!,Streckung,,,,Palette;;!;12;sx=127,ix=128,pal=11,o1=0";

// ---------------------------------------------------------------------------------------------
// Regenbogen Funkeln: dim rainbow by height, slowly shifting; bright rainbow sparkles pop and fade (~0.5 s).
// Per LED a 4 s cycle (900 per hour) with a stateless random decision whether and when it sparkles.
// sliders: speed, sparkle density, base brightness; check: palette
// ---------------------------------------------------------------------------------------------
static constexpr float RB_SP_PERIOD = 4.0f;
static constexpr uint32_t RB_SP_CYCLES = 900;

static void mode_rb_sparkle(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool usePal = SEGMENT.check1;
  const float dens = float(SEGMENT.intensity) * (0.6f / 255.0f);                  // chance per LED and cycle
  const float baseB = float(SEGMENT.custom1) * (1.0f / 255.0f);
  const float drift = t * (256.0f * 60.0f / 3600.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    uint32_t base = rbCol(usePal, float(p.h) * 0.8f - drift, baseB);
    float u = t + float(hash32(uint32_t(ph) * 31u + 5u) & 0xFFFF) * (RB_SP_PERIOD / 65536.0f);
    float cf = floorf(u / RB_SP_PERIOD);
    float tau = u - cf * RB_SP_PERIOD;
    uint32_t hs = hash32(hash32(uint32_t(ph) + 3u) + (uint32_t(cf) % RB_SP_CYCLES) * 977u);
    if (float(hs & 0xFF) * (1.0f / 255.0f) >= dens) return base;
    float st = float((hs >> 8) & 0xFF) * (1.0f / 255.0f) * (RB_SP_PERIOD - 0.6f);
    float w = tau - st;
    if (w < 0.0f || w >= 0.6f) return base;
    float env = w < 0.08f ? w * (1.0f / 0.08f) : (1.0f - (w - 0.08f) * (1.0f / 0.52f));
    if (w >= 0.08f) env *= env;
    uint32_t sp = rbCol(usePal, float((hs >> 16) & 0xFF));
    return color_blend(base, sp, toU8(env * 255.0f));
  });
}
static const char _data_FX_MODE_RB_SPARKLE[] PROGMEM = "Regenbogen Funkeln@!,Funkeln,Basis,,,Palette;;!;12;sx=127,ix=128,c1=60,pal=11,o1=0";

// ---------------------------------------------------------------------------------------------
// Xmas Candy Stick: white base, thick red helical stripes with a thin dark-red pinstripe beside each, soft edges,
// slow rotation (15 s per turn) and a faint white shine running up the stripes.
// sliders: speed, stripe count (1..6), stripe width (red share 20..60 %), twist (0..6 turns); check: own colours
// ---------------------------------------------------------------------------------------------
static void mode_xmas_candystick(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool own = SEGMENT.check1;
  const uint32_t cRed   = own ? SEGCOLOR(0) : RGBW32(225, 0, 15, 0);
  const uint32_t cWhite = own ? SEGCOLOR(1) : RGBW32(255, 255, 255, 0);
  const uint32_t cPin   = color_fade(cRed, 110);
  const float N = float(1 + (unsigned(SEGMENT.intensity) * 6u) / 256u);            // integer: no seam
  const float w = 0.5f * (0.2f + float(SEGMENT.custom1) * (0.4f / 255.0f));        // half width of red, in stripe periods
  const float turns = float(SEGMENT.custom2) * (6.0f / 255.0f);
  const float rot = t * (240.0f / 3600.0f);                                         // 240 turns per hour
  const float shiny = t * (600.0f / 3600.0f);                                       // 1 highlight per 6 s
  const float e = 0.025f, pinC = w + 0.07f, pinW = 0.022f;
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float ph = float(p.a) * (1.0f / 256.0f) + float(p.h) * (turns / 255.0f) - rot;
    float f = frac(ph * N);
    float d = fabsf(f - 0.5f);
    float kr = 1.0f - sstep(w - e, w + e, d);
    float kp = 1.0f - sstep(pinW - e * 0.6f, pinW + e * 0.6f, fabsf(d - pinC));
    if (f < 0.5f) kp = 0.0f;                                                        // pinstripe on one side only
    uint32_t c = color_blend(cWhite, cRed, toU8(kr * 255.0f));
    c = color_blend(c, cPin, toU8(kp * 255.0f));
    float s = 0.5f + 0.5f * sinf(RB_TWO_PI * (float(p.h) * (1.5f / 255.0f) - shiny));
    s = s * s * s * s;
    return color_blend(c, cWhite, toU8(s * 0.45f * clamp01(kr + kp) * 255.0f));
  });
}
static const char _data_FX_MODE_XMAS_CANDYSTICK[] PROGMEM = "Xmas Candy Stick@!,Streifen,Breite,Windung,,Eigene Farben;!,!;;12;sx=127,ix=102,c1=128,c2=128,o1=0";

// ---------------------------------------------------------------------------------------------
void registerEffectsRainbow() {
  strip.addEffect(255, &mode_rb_rise,          _data_FX_MODE_RB_RISE);
  strip.addEffect(255, &mode_rb_spiral,        _data_FX_MODE_RB_SPIRAL);
  strip.addEffect(255, &mode_rb_spheres,       _data_FX_MODE_RB_SPHERES);
  strip.addEffect(255, &mode_rb_plane,         _data_FX_MODE_RB_PLANE);
  strip.addEffect(255, &mode_rb_sparkle,       _data_FX_MODE_RB_SPARKLE);
  strip.addEffect(255, &mode_xmas_candystick,  _data_FX_MODE_XMAS_CANDYSTICK);
}

} // namespace layout3d
