// Calm effects for layout3d ("Ruhig ..."): slow, soft, no hard flashing, most of the tree stays lit.
// Formulas are mirrored in tools/layout3d/preview_effects.py - keep both in sync.
// Design rules: time comes from beginFx() (speed 127 = 1 scaled second per second); per-LED random
// cycles are stateless (hash of LED index + cycle number) and their period divides T_WRAP, so the
// hourly wrap of the effect clock is invisible.
#include "fx_common.h"

namespace layout3d {

static constexpr uint32_t CALM_WARM  = RGBW32(255, 190, 110, 0);
static constexpr uint32_t CALM_COOL  = RGBW32(205, 225, 255, 0);
static constexpr uint32_t CALM_INDIGO = RGBW32(40, 45, 210, 0);
static constexpr uint32_t CALM_AMBER = RGBW32(255, 140, 20, 0);
static constexpr uint32_t CALM_GOLD  = RGBW32(255, 185, 45, 0);
static constexpr float TWO_PI_F = 6.2831853f;

static inline float u8f(uint32_t v) { return float(v & 0xFF) * (1.0f / 255.0f); }
// smooth bump 0..1..0 for x in 0..1
static inline float bump(float x) { float s = sinf(3.14159265f * clamp01(x)); return s * s; }

// ---------------------------------------------------------------------------------------------
// Ruhig Warmes Gluehen: whole tree warm white, brightness drifts slowly with 3D noise (never dark).
// sliders: speed, depth; check: use the palette instead of warm white
// ---------------------------------------------------------------------------------------------
static void mode_calm_glow(void) {
  Hdr* h = beginFx(sizeof(float) * 2);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  // noise offsets in their own accumulators, wrapped at the uint16 noise period (65536), so the
  // hourly clock wrap does not teleport the noise field
  float* off = stateOf<float>(h);
  if (SEGENV.call == 0) { off[0] = 0.0f; off[1] = 0.0f; }
  off[0] += h->dt * 8.0f; if (off[0] >= 65536.0f) off[0] -= 65536.0f;
  off[1] += h->dt * 5.0f; if (off[1] >= 65536.0f) off[1] -= 65536.0f;
  const float depth = float(SEGMENT.intensity) * (1.0f / 255.0f);
  const bool usePal = SEGMENT.check1;
  const uint16_t ty = (uint16_t)(int)off[0];                  // pattern drifts upwards
  const uint16_t tz = (uint16_t)(int)off[1];
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    uint16_t nx = (uint16_t)((unsigned(p.x) * 40u) >> 4);
    uint16_t ny = (uint16_t)((unsigned(p.y) * 40u) >> 4) - ty;
    uint16_t nz = (uint16_t)((unsigned(p.z) * 40u) >> 4) + tz;
    float v = float(perlin8(nx, ny, nz));
    float n = clamp01(0.5f + (v - 128.0f) * (1.0f / 130.0f));
    float b = 1.0f - depth * (1.0f - n);
    if (usePal) {
      uint8_t idx = (uint8_t)(int)wrap256(float(p.h) * 0.6f + (v - 128.0f) * 0.5f + t * (256.0f * 16.0f / 3600.0f));   // whole cycles per hour
      return palColWrap(idx, toU8(b * 255.0f));
    }
    return scaled(CALM_WARM, b);
  });
}
static const char _data_FX_MODE_CALM_GLOW[] PROGMEM = "Ruhig Warmes Gluehen@!,Tiefe,,,,Palette;!,!;!;12;sx=127,ix=100,pal=31,o1=0";

// ---------------------------------------------------------------------------------------------
// Ruhig Lichterkette: classic fairy lights, every LED a fixed palette colour that breathes subtly.
// sliders: speed, breathing depth; check: warm white only
// ---------------------------------------------------------------------------------------------
static void mode_calm_fairy(void) {
  Hdr* h = beginFx(sizeof(float) * 2);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  // noise offsets in their own accumulators, wrapped at the uint16 noise period (65536), so the
  // hourly clock wrap does not teleport the noise field
  float* off = stateOf<float>(h);
  if (SEGENV.call == 0) { off[0] = 0.0f; off[1] = 0.0f; }
  off[0] += h->dt * 8.0f; if (off[0] >= 65536.0f) off[0] -= 65536.0f;
  off[1] += h->dt * 5.0f; if (off[1] >= 65536.0f) off[1] -= 65536.0f;
  const float depth = float(SEGMENT.intensity) * (1.0f / 255.0f);
  const bool warm = SEGMENT.check1;
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P&) -> uint32_t {
    uint32_t hs = hash32(uint32_t(ph) * 2654435761u + 11u);
    // rate = k/3600 Hz (k integer): the breathing phase is continuous across the hourly clock wrap
    float rate = float(500u + ((hs >> 8) % 400u)) * (1.0f / 3600.0f);          // 4 .. 7.2 s per breath
    float x = frac(t * rate + float((hs >> 20) & 0xFF) * (1.0f / 256.0f));
    float b = 1.0f - depth * (0.5f - 0.5f * cosf(TWO_PI_F * x));
    if (warm) return scaled(CALM_WARM, b);
    return palCol((uint8_t)(hs & 0xFF), toU8(b * 255.0f));
  });
}
static const char _data_FX_MODE_CALM_FAIRY[] PROGMEM = "Ruhig Lichterkette@!,Atmen,,,,Warmweiss;!,!;!;12;sx=127,ix=77,pal=48,o1=0";

// ---------------------------------------------------------------------------------------------
// Ruhig Farbverlauf: palette gradient by height drifting very slowly upwards (~115 s per cycle).
// sliders: speed, stretch
// ---------------------------------------------------------------------------------------------
static void mode_calm_gradient(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const float s = 0.25f + float(SEGMENT.intensity) * (1.0f / 85.33f);            // palette cycles over the height
  const float drift = t * (256.0f * 32.0f / 3600.0f);                           // whole cycles per hour: seamless wrap
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    return palColWrap((uint8_t)(int)wrap256(float(p.h) * s - drift));
  });
}
static const char _data_FX_MODE_CALM_GRADIENT[] PROGMEM = "Ruhig Farbverlauf@!,Streckung;!,!;!;12;sx=127,ix=64,pal=31";

// ---------------------------------------------------------------------------------------------
// Ruhig Sanfte Drehung: palette by angle around the trunk, rotating slowly (~50 s per turn). The palette
// runs forward and back around the tree, so there is no seam. sliders: speed, twist over the height
// ---------------------------------------------------------------------------------------------
static void mode_calm_rotate(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const float twist = float(SEGMENT.intensity) * (1.0f / 255.0f);               // turns over the full height
  const float rot = t * (256.0f * 72.0f / 3600.0f);                             // 1 turn per 50 s
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t, const P& p) -> uint32_t {
    float u = wrap256(float(p.a) + float(p.h) * twist - rot);
    float f = u < 128.0f ? u * 2.0f : (256.0f - u) * 2.0f;                      // triangle fold
    return palCol((uint8_t)(int)(f > 255.0f ? 255.0f : f));
  });
}
static const char _data_FX_MODE_CALM_ROTATE[] PROGMEM = "Ruhig Sanfte Drehung@!,Windung;!,!;!;12;sx=127,ix=64,pal=6";

// ---------------------------------------------------------------------------------------------
// Ruhig Winternacht: dim indigo base, a handful of LEDs slowly fade up to cool white and back (3-6 s).
// sliders: speed, amount of stars, base brightness
// ---------------------------------------------------------------------------------------------
static constexpr float NIGHT_PERIOD = 40.0f;      // divides T_WRAP (90 cycles per hour)
static constexpr uint32_t NIGHT_CYCLES = 90;

static void mode_calm_winter(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const float amount = float(SEGMENT.intensity) * (1.0f / 255.0f);
  const uint32_t base = scaled(CALM_INDIGO, float(SEGMENT.custom1) * (1.0f / 255.0f));
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P&) -> uint32_t {
    float u = t + float(hash32(uint32_t(ph) * 31u + 7u) & 0xFFFF) * (NIGHT_PERIOD / 65536.0f);
    float cf = floorf(u / NIGHT_PERIOD);
    float tau = u - cf * NIGHT_PERIOD;
    uint32_t hs = hash32(hash32(uint32_t(ph) + 1u) + (uint32_t(cf) % NIGHT_CYCLES) * 977u);
    if (u8f(hs) >= amount) return base;
    float D = 3.0f + 3.0f * u8f(hs >> 16);
    float st = u8f(hs >> 8) * (NIGHT_PERIOD - D);
    if (tau < st || tau >= st + D) return base;
    return color_blend(base, CALM_COOL, toU8(bump((tau - st) / D) * 255.0f));
  });
}
static const char _data_FX_MODE_CALM_WINTER[] PROGMEM = "Ruhig Winternacht@!,Sterne,Basis;;;12;sx=127,ix=128,c1=90";

// ---------------------------------------------------------------------------------------------
// Ruhig Gluehwuermchen: amber base, LEDs swell to gold and fade (4-8 s). A static 3D noise field decides
// *when* in the cycle an LED may glow, so neighbours in space tend to glow together.
// sliders: speed, density
// ---------------------------------------------------------------------------------------------
static void mode_calm_fireflies(void) {
  Hdr* h = beginFx(0);
  if (!h) { fxFallback(); return; }
  const float t = h->t;
  const float dens = float(SEGMENT.intensity) * (1.0f / 255.0f);
  const float cf = floorf(t / NIGHT_PERIOD);
  const float tau = t - cf * NIGHT_PERIOD;
  const uint32_t cyc = uint32_t(cf) % NIGHT_CYCLES;
  const uint32_t base = scaled(CALM_AMBER, 0.2f);
  Mapper m(SEGMENT);
  m.each([&](unsigned, uint16_t ph, const P& p) -> uint32_t {
    uint32_t hs = hash32(hash32(uint32_t(ph) + 101u) + cyc * 977u);
    if (u8f(hs) >= dens) return base;
    float D = 4.0f + 4.0f * u8f(hs >> 16);
    float v = float(perlin8((uint16_t)((unsigned(p.x) * 40u) >> 4), (uint16_t)((unsigned(p.y) * 40u) >> 4),
                            (uint16_t)((unsigned(p.z) * 40u) >> 4)));
    float nn = clamp01((v - 70.0f) * (1.0f / 116.0f));
    float st = nn * (NIGHT_PERIOD - 20.0f) + u8f(hs >> 8) * 12.0f;
    if (tau < st || tau >= st + D) return base;
    return color_blend(base, CALM_GOLD, toU8(bump((tau - st) / D) * 255.0f));
  });
}
static const char _data_FX_MODE_CALM_FIREFLIES[] PROGMEM = "Ruhig Gluehwuermchen@!,Dichte;;;12;sx=127,ix=230";

// ---------------------------------------------------------------------------------------------
void registerEffectsCalm() {
  strip.addEffect(255, &mode_calm_glow,      _data_FX_MODE_CALM_GLOW);
  strip.addEffect(255, &mode_calm_fairy,     _data_FX_MODE_CALM_FAIRY);
  strip.addEffect(255, &mode_calm_gradient,  _data_FX_MODE_CALM_GRADIENT);
  strip.addEffect(255, &mode_calm_rotate,    _data_FX_MODE_CALM_ROTATE);
  strip.addEffect(255, &mode_calm_winter,    _data_FX_MODE_CALM_WINTER);
  strip.addEffect(255, &mode_calm_fireflies, _data_FX_MODE_CALM_FIREFLIES);
}

} // namespace layout3d
