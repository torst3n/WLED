#pragma once
// helpers shared by fx_3d.cpp and fx_xmas.cpp (internal)
#include "layout3d.h"
#include <math.h>

namespace layout3d {

// All distances are in layout units (0..255, trunk at x = z = 128, height 0..255).
// Effect time "t" is in scaled seconds: speed 127 = 1 unit per second, advanced every frame (no jumps when
// the speed slider moves). The Python preview uses the same definition.
static constexpr double T_WRAP = 3600.0;

struct Hdr {
  float    t;      // scaled seconds, wrapped every T_WRAP so float precision never degrades
  double   tAcc;   // unwrapped accumulator
  float    dt;     // scaled seconds of this frame
  uint32_t last;   // strip.now of the previous frame
};

// Allocates Hdr + extra bytes of state in SEGENV.data and advances the time. nullptr if out of memory.
static inline Hdr* beginFx(size_t extra) {
  if (!SEGENV.allocateData(sizeof(Hdr) + extra)) return nullptr;
  Hdr* h = reinterpret_cast<Hdr*>(SEGENV.data);
  if (SEGENV.call == 0) { h->t = 0.0f; h->tAcc = 0.0; h->dt = 0.0f; h->last = strip.now; }
  uint32_t ms = strip.now - h->last;
  if (ms > 200) ms = 200;                      // long pauses (segment off, debugger) must not teleport the animation
  h->last = strip.now;
  h->dt = float(ms) * 0.001f * float(SEGMENT.speed + 1) * (1.0f / 128.0f);
  h->tAcc += h->dt;
  // Wrap after ~1 h of scaled time: one invisible-ish jump per hour instead of float time losing
  // precision (stutter after ~3 days, frozen after ~6 days). Effects needing a seamless loop use their own cycle.
  if (h->tAcc >= T_WRAP) h->tAcc -= T_WRAP;
  h->t = float(h->tAcc);
  return h;
}

template <typename S> static inline S* stateOf(Hdr* h) { return reinterpret_cast<S*>(h + 1); }

static inline uint32_t hash32(uint32_t x) {
  x ^= x >> 16; x *= 0x7feb352dU; x ^= x >> 15; x *= 0x846ca68bU; x ^= x >> 16;
  return x;
}
static inline float frac(float v) { return v - floorf(v); }
// v mod 256, always in [0, 256) (fmodf keeps the sign of v)
static inline float wrap256(float v) { return v - 256.0f * floorf(v * (1.0f / 256.0f)); }
static inline float clamp01(float v) { return v < 0.0f ? 0.0f : (v > 1.0f ? 1.0f : v); }
static inline uint8_t toU8(float v) { return v <= 0.0f ? 0 : (v >= 255.0f ? 255 : (uint8_t)(v + 0.5f)); }
static inline float rnd01() { return float(hw_random16()) * (1.0f / 65536.0f); }
static inline float rndRange(float lo, float hi) { return lo + (hi - lo) * rnd01(); }

// palette colour for index idx (0..255, wraps) scaled by brightness bri (0..255)
static inline uint32_t palCol(uint8_t idx, uint8_t bri = 255) {
  return SEGMENT.color_from_palette(idx, false, false, 0, bri);
}

// same, but wrapping 255 -> 0 smoothly (for indices that scroll through the palette)
static inline uint32_t palColWrap(uint8_t idx, uint8_t bri = 255) {
  return SEGMENT.color_from_palette(idx, false, true, 0, bri);
}

static inline void fxFallback() { SEGMENT.fill(SEGCOLOR(0)); }

} // namespace layout3d

namespace layout3d {

// circular distance of two 8-bit angles (0..128)
static inline int angDiff(uint8_t a, uint8_t b) {
  int d = int((uint8_t)(a - b));
  return d > 128 ? 256 - d : d;
}
// colour c scaled by b (0..1)
static inline uint32_t scaled(uint32_t c, float b) { return color_fade(c, toU8(b * 255.0f)); }

} // namespace layout3d
