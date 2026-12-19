// Generic 3D effects for layout3d. Own implementation; the ideas are inspired by MoonLight's 3D effects.
// Formulas are mirrored in tools/layout3d/preview_effects.py - keep both in sync.
#include "fx_common.h"

namespace layout3d {

// ---------------------------------------------------------------------------------------------
// 3D Ebenen: a plane of light sweeps along X / Y / Z, or rotates like a door around the trunk.
// sliders: speed, thickness, colour change; checks: axis X, axis Z, rotate (door)
// ---------------------------------------------------------------------------------------------
static void mode_3d_planes(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const bool axisX = SEGMENT.check1, axisZ = SEGMENT.check2, door = SEGMENT.check3;
  const float w = 4.0f + float(SEGMENT.intensity) * 0.3f;        // half thickness in layout units
  const float colorRate = float(SEGMENT.custom1) * 0.3f;          // palette steps per scaled second
  const float posY = 127.5f + 120.0f * sinf(t * 0.6f);            // plane position for the sweep modes
  const float ang = t * 0.8f;
  const float ca = cosf(ang), sa = sinf(ang);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float coord, d;
    const float dx = float(p.x) - 128.0f, dz = float(p.z) - 128.0f;
    if (door)        { coord = dx * ca + dz * sa; d = coord; }
    else if (axisX)  { coord = float(p.x); d = coord - posY; }
    else if (axisZ)  { coord = float(p.z); d = coord - posY; }
    else             { coord = float(p.h); d = coord - posY; }
    float a = 1.0f - fabsf(d) / w;
    if (a <= 0.0f) return 0;
    uint8_t idx = (uint8_t)(int)(t * colorRate + coord * 0.5f);
    return palCol(idx, toU8(a * a * 255.0f));
  });
  return;
}
static const char _data_FX_MODE_3D_PLANES[] PROGMEM = "3D Ebenen@!,Dicke,Farbwechsel,,,Achse X,Achse Z,Tuer drehen;!,!;!;12;sx=90,ix=60,c1=40,pal=6";

// ---------------------------------------------------------------------------------------------
// 3D Kugel: hollow sphere shell on a Lissajous path, radius breathing.
// sliders: speed, size, shell thickness
// ---------------------------------------------------------------------------------------------
static void mode_3d_sphere(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const float cx = 128.0f + 45.0f * sinf(t * 0.7f);
  const float cy = 120.0f + 80.0f * sinf(t * 1.1f + 1.0f);
  const float cz = 128.0f + 45.0f * cosf(t * 0.9f);
  const float R = (25.0f + float(SEGMENT.intensity) * 0.35f) * (1.0f + 0.3f * sinf(t * 2.0f));
  const float w = 6.0f + float(SEGMENT.custom1) * 0.12f;
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float dx = float(p.x) - cx, dy = float(p.y) - cy, dz = float(p.z) - cz;
    float dist = sqrtf(dx * dx + dy * dy + dz * dz);
    float a = 1.0f - fabsf(dist - R) / w;
    if (a <= 0.0f) return 0;
    return palCol((uint8_t)(int)(t * 15.0f + dist), toU8(a * a * 255.0f));
  });
  return;
}
static const char _data_FX_MODE_3D_SPHERE[] PROGMEM = "3D Kugel@!,Groesse,Dicke;!,!;!;12;sx=80,ix=100,c1=60,pal=11";

// ---------------------------------------------------------------------------------------------
// 3D Feenstaub: LEDs near the surface h = 127.5 * (1 + sin(dist_xz / interval + 3 t)) light up
// (on/off, palette index = hueBase(t) + x*3 + z*7). On the sparse tree this looks like fairy dust.
// sliders: speed, interval, band thickness; check: trail (fade instead of hard clear)
// ---------------------------------------------------------------------------------------------
static void mode_3d_fairydust(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const float interval = 2.0f + float(SEGMENT.intensity) * 0.0625f;   // 128 -> 10 units per radian
  const float band = 4.0f + float(SEGMENT.custom1) * 0.1f;            // half thickness in height units
  const bool trail = SEGMENT.check1;
  const uint8_t hueBase = (uint8_t)(int)(t * 12.0f);
  if (trail) SEGMENT.fadeToBlackBy(40);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float dx = float(p.x) - 128.0f, dz = float(p.z) - 128.0f;
    float dist = sqrtf(dx * dx + dz * dz);
    float surf = 127.5f * (1.0f + sinf(dist / interval + t * 3.0f));
    if (fabsf(float(p.h) - surf) > band) return 0;
    // /9: MoonLight used grid cells (~9 layout units each), keeps the same colour spread across the tree
    return palCol((uint8_t)(hueBase + (p.x * 3 + p.z * 7) / 9));
  }, trail);
  return;
}
static const char _data_FX_MODE_3D_FAIRYDUST[] PROGMEM = "3D Feenstaub@!,Abstand,Dicke,,,Nachleuchten;!;!;12;sx=90,ix=128,c1=64,pal=31";

// ---------------------------------------------------------------------------------------------
// 3D Regen: drops fall through the tree, an LED lights up near a drop, with a short tail above it.
// sliders: speed, amount, drop size
// ---------------------------------------------------------------------------------------------
struct Drop { float y; float v; int8_t x, z; uint8_t hue; uint8_t on; };
static constexpr unsigned RAIN_MAX = 24;
static constexpr float RAIN_TAIL = 50.0f;

static void mode_3d_rain(void) {
  Hdr* h = beginFx(sizeof(Drop) * RAIN_MAX);
  if (!h) { fxFallback(); return; }
  Drop* d = stateOf<Drop>(h);
  const unsigned active = 4 + (unsigned(SEGMENT.intensity) * 20) / 255;
  const float rh = 10.0f + float(SEGMENT.custom1) * 0.05f;
  for (unsigned k = 0; k < active; k++) {
    if (d[k].on && d[k].y > -RAIN_TAIL) { d[k].y -= d[k].v * h->dt; continue; }
    float ang = rndRange(0.0f, 6.2831853f), rad = 85.0f * sqrtf(rnd01());
    d[k].x = (int8_t)(rad * sinf(ang));
    d[k].z = (int8_t)(rad * cosf(ang));
    d[k].y = (SEGENV.call == 0 && !d[k].on) ? rndRange(0.0f, 300.0f) : 255.0f + rndRange(0.0f, 80.0f);
    d[k].v = rndRange(150.0f, 250.0f);
    d[k].hue = hw_random8();
    d[k].on = 1;
  }
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float best = 0.0f; uint8_t hue = 0;
    for (unsigned k = 0; k < active; k++) {
      float dx = float(p.x) - 128.0f - d[k].x, dz = float(p.z) - 128.0f - d[k].z;
      float dh2 = dx * dx + dz * dz;
      if (dh2 >= rh * rh) continue;
      float dy = float(p.h) - d[k].y;
      if (dy < -rh || dy > RAIN_TAIL) continue;
      float b = (dy <= 0.0f) ? 1.0f : (1.0f - dy / RAIN_TAIL);
      b *= b * (1.0f - dh2 / (rh * rh));
      if (b > best) { best = b; hue = d[k].hue + (p.h >> 2); }
    }
    return best > 0.02f ? palCol(hue, toU8(best * 255.0f)) : 0u;
  });
  return;
}
static const char _data_FX_MODE_3D_RAIN[] PROGMEM = "3D Regen@!,Menge,Tropfengroesse;!,!;!;12;sx=110,ix=140,c1=120,pal=9";

// ---------------------------------------------------------------------------------------------
// 3D Nebel: slowly drifting 3D noise field mapped to the palette; dark gaps like fog banks.
// sliders: speed, density (gap threshold), noise scale
// ---------------------------------------------------------------------------------------------
static void mode_3d_fog(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const uint16_t sc16 = 24 + SEGMENT.custom1 / 4;                  // noise units per layout unit * 16
  const uint16_t tz = (uint16_t)(int)(t * 60.0f);
  const uint16_t ty = (uint16_t)(int)(t * 30.0f);
  const float thr = 90.0f + float(SEGMENT.intensity) * 0.25f;
  const uint8_t hueShift = (uint8_t)(int)(t * 8.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    uint16_t nx = (uint16_t)((unsigned(p.x) * sc16) >> 4);
    uint16_t ny = (uint16_t)((unsigned(p.y) * sc16) >> 4) - ty;
    uint16_t nz = (uint16_t)((unsigned(p.z) * sc16) >> 4) + tz;
    uint8_t v = perlin8(nx, ny, nz);
    float b = (float(v) - thr) * 4.0f;
    if (b <= 0.0f) return 0;
    return palCol((uint8_t)(v + hueShift), toU8(b));
  });
  return;
}
static const char _data_FX_MODE_3D_FOG[] PROGMEM = "3D Nebel@!,Dichte,Massstab;!,!;!;12;sx=60,ix=128,c1=64,pal=7";

// ---------------------------------------------------------------------------------------------
// 3D Polarlicht: vertical curtains (noise over the horizontal plane) with a wavering height envelope.
// sliders: speed, brightness, curtain width
// ---------------------------------------------------------------------------------------------
static void mode_3d_aurora(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const unsigned c = 2 + SEGMENT.custom1 / 64;                     // horizontal noise frequency
  const uint16_t t1 = (uint16_t)(int)(t * 40.0f);
  const uint16_t t3 = (uint16_t)(int)(t * 30.0f) + 9000;
  const uint16_t t2 = (uint16_t)(int)(t * 80.0f);
  const uint8_t  hueShift = (uint8_t)(int)(t * 3.0f);
  const float gain = float(SEGMENT.intensity) / 255.0f;
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    uint8_t n1 = perlin8((uint16_t)(p.x * c), (uint16_t)(p.z * c), t1);
    float cv = clamp01((float(n1) - 100.0f) / 80.0f);
    if (cv <= 0.0f) return 0;
    uint8_t n3 = perlin8((uint16_t)(p.x * 2), (uint16_t)(p.z * 2), t3);
    float hc = 140.0f + (float(n3) - 128.0f) * 0.7f;
    float env = clamp01(1.0f - fabsf(float(p.h) - hc) / 110.0f);
    if (env <= 0.0f) return 0;
    uint8_t ray = perlin8((uint16_t)(p.x * 12), (uint16_t)(p.z * 12), t2);
    float b = cv * env * (0.5f + 0.5f * float(ray) / 255.0f) * gain;
    return palCol((uint8_t)(p.h / 2 + n3 / 4 + hueShift), toU8(b * 255.0f));
  });
  return;
}
static const char _data_FX_MODE_3D_AURORA[] PROGMEM = "3D Polarlicht@!,Helligkeit,Vorhangbreite;!,!;!;12;sx=50,ix=230,c1=64,pal=50";

// ---------------------------------------------------------------------------------------------
// 3D Sternenhimmel: every LED twinkles with its own phase and rate; a few rare bright white stars.
// sliders: speed, star density, bright stars
// ---------------------------------------------------------------------------------------------
static void mode_3d_stars(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const unsigned density = SEGMENT.intensity;                      // 0..255 of the LEDs take part
  const unsigned bright  = SEGMENT.custom1 / 16;                   // 0..15 of 16 LEDs are "bright stars"
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P&) -> uint32_t {
    uint32_t hs = hash32(ph + 77u);
    if ((hs & 0xFF) >= density) return 0;
    bool star = ((hs >> 24) & 0x0F) < bright && ((hs >> 28) & 0x03) == 0;
    float rate  = 0.12f + float((hs >> 8) & 0xFF) * (0.35f / 255.0f);
    float phase = frac(t * rate * (star ? 0.6f : 1.0f) + float((hs >> 16) & 0xFF) / 255.0f);
    float tri = 1.0f - fabsf(2.0f * phase - 1.0f);
    float b = star ? tri * tri : tri * tri * tri * tri;
    if (star) return color_blend(palCol((uint8_t)(hs >> 16), toU8(b * 255.0f)), RGBW32(255, 255, 255, 0), 150);
    return palCol((uint8_t)(hs >> 16), toU8(b * 200.0f));
  });
  return;
}
static const char _data_FX_MODE_3D_STARS[] PROGMEM = "3D Sternenhimmel@!,Dichte,Helle Sterne;!,!;!;12;sx=70,ix=200,c1=64,pal=7";

// ---------------------------------------------------------------------------------------------
// 3D Feuerwerk: rockets rise from the bottom and burst into an expanding spherical shell of sparks
// that fades and sinks. Up to 4 rockets. sliders: speed, rate, burst size
// ---------------------------------------------------------------------------------------------
struct Rocket { float x, y, z, tgt, age, R; uint8_t phase, hue; };   // phase 0 idle, 1 rising, 2 burst
struct FwState { float nextAt; Rocket r[4]; };
static constexpr float FW_RISE_V = 170.0f;
static constexpr float FW_LIFE = 2.2f;

static void mode_3d_fireworks(void) {
  Hdr* h = beginFx(sizeof(FwState));
  if (!h) { fxFallback(); return; }
  FwState* s = stateOf<FwState>(h);
  const float t = h->t;
  if (SEGENV.call == 0) s->nextAt = 0.3f;
  if (t >= s->nextAt) {
    for (auto& r : s->r) if (r.phase == 0) {
      float ang = rndRange(0.0f, 6.2831853f), rad = 35.0f * sqrtf(rnd01());
      r.x = 128.0f + rad * sinf(ang); r.z = 128.0f + rad * cosf(ang);
      r.y = 0.0f; r.tgt = rndRange(120.0f, 215.0f); r.age = 0.0f;
      r.R = 35.0f + float(SEGMENT.custom1) * 0.25f;
      r.hue = hw_random8(); r.phase = 1;
      break;
    }
    s->nextAt = t + rndRange(0.4f, 1.6f) * (3.2f - float(SEGMENT.intensity) * (2.4f / 255.0f));
  }
  for (auto& r : s->r) {
    if (r.phase == 1) { r.y += FW_RISE_V * h->dt; if (r.y >= r.tgt) { r.phase = 2; r.age = 0.0f; } }
    else if (r.phase == 2) { r.age += h->dt; if (r.age > FW_LIFE) r.phase = 0; }
  }
  const uint32_t flick = (uint32_t)(int)(t * 14.0f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    uint32_t col = 0;
    for (const auto& r : s->r) {
      if (r.phase == 1) {
        float dx = float(p.x) - r.x, dz = float(p.z) - r.z, dy = r.y - float(p.y);
        if (dx * dx + dz * dz < 81.0f && dy > -4.0f && dy < 35.0f) {
          float b = clamp01(1.0f - (dy > 0 ? dy : 0.0f) / 35.0f);
          col = color_add(col, RGBW32(toU8(255 * b), toU8(190 * b), toU8(90 * b), 0));
        }
      } else if (r.phase == 2) {
        float life = 1.0f - r.age / FW_LIFE;
        float cy = r.tgt - 30.0f * r.age * r.age;
        float Rt = r.R * (1.0f - expf(-r.age * 4.0f));
        float dx = float(p.x) - r.x, dy = float(p.y) - cy, dz = float(p.z) - r.z;
        float dist = sqrtf(dx * dx + dy * dy + dz * dz);
        float w = 7.0f + 6.0f * life;
        float a = 1.0f - fabsf(dist - Rt) / w;
        if (a <= 0.0f) continue;
        float spark = ((hash32(ph * 131u + flick) & 0xFF) > 70) ? 1.0f : 0.15f;
        float b = a * life * sqrtf(life) * spark;
        col = color_add(col, palCol((uint8_t)(r.hue + int(dist * 1.5f)), toU8(b * 255.0f)));
      }
    }
    return col;
  });
  return;
}
static const char _data_FX_MODE_3D_FIREWORKS[] PROGMEM = "3D Feuerwerk@!,Rate,Groesse;!,!;!;12;sx=128,ix=128,c1=128,pal=0";

// ---------------------------------------------------------------------------------------------
void registerEffects3d() {
  strip.addEffect(255, &mode_3d_planes,    _data_FX_MODE_3D_PLANES);
  strip.addEffect(255, &mode_3d_sphere,    _data_FX_MODE_3D_SPHERE);
  strip.addEffect(255, &mode_3d_fairydust, _data_FX_MODE_3D_FAIRYDUST);
  strip.addEffect(255, &mode_3d_rain,      _data_FX_MODE_3D_RAIN);
  strip.addEffect(255, &mode_3d_fog,       _data_FX_MODE_3D_FOG);
  strip.addEffect(255, &mode_3d_aurora,    _data_FX_MODE_3D_AURORA);
  strip.addEffect(255, &mode_3d_stars,     _data_FX_MODE_3D_STARS);
  strip.addEffect(255, &mode_3d_fireworks, _data_FX_MODE_3D_FIREWORKS);
}

} // namespace layout3d
