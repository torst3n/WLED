#pragma once
// layout3d - 3D LED coordinates for WLED effects.
//
// Public API for effects (see README.md):
//   layout3d::loaded()  / layout3d::count()
//   layout3d::get(physicalIndex)                  -> P with all modifiers applied
//   layout3d::physicalIndexForSegmentPixel(seg,i) -> physical LED of a segment pixel
//   layout3d::Mapper                              -> convenience wrapper used by the effects
//
// Coordinate convention (all 0..255): y/h = height (0 bottom, 255 top), x/z horizontal with the trunk
// at 128/128, a = angle around the vertical axis (atan2(x-128, z-128) scaled to 0..255),
// r = distance from the axis, normalised to the largest radius of the layout.

#include "wled.h"

namespace layout3d {

struct P {
  uint8_t x, y, z;  // position
  uint8_t h;        // height (== y unless the layout is tilted)
  uint8_t a;        // angle around the vertical axis
  uint8_t r;        // radius from the axis (0..255, relative to the widest point of the layout)
};

constexpr uint16_t NO_LED = 0xFFFF;

bool     loaded();                // true if /layout3d.json was loaded (false: synthetic cone fallback)
uint16_t count();                 // number of LEDs of the active layout (0 if there is none yet)
P        get(uint16_t physicalIndex);  // modifiers applied; all-zero P for indexes >= count()

// Physical LED of segment pixel i (i = index as given to SEGMENT.setPixelColor(), or x + y*SEG_W in 2D).
// Respects reverse and the active ledmap. Grouping 1 / spacing 0 / no mirror are required (not handled).
// Returns NO_LED for pixels without LED.
uint16_t physicalIndexForSegmentPixel(const Segment& seg, unsigned i);

// Called by effects once per frame before reading coordinates (cheap, caches sin/cos of the modifiers).
void beginFrame();

// Wraps one segment: iterates virtual pixels (1D: SEGLEN, 2D: SEG_W*SEG_H) and sets pixels.
class Mapper {
  public:
    explicit Mapper(const Segment& seg) : _seg(seg), _is2D(seg.is2D()) {
      beginFrame();
      _w = _is2D ? Segment::vWidth() : Segment::vLength();
      _len = _is2D ? _w * Segment::vHeight() : Segment::vLength();
    }
    unsigned length() const { return _len; }
    uint16_t phys(unsigned i) const { return physicalIndexForSegmentPixel(_seg, i); }
    // coordinates of virtual pixel i; false if the pixel has no LED in the layout
    bool point(unsigned i, P& p) const {
      uint16_t ph = phys(i);
      if (ph == NO_LED || ph >= count()) return false;
      p = get(ph);
      return true;
    }
    void set(unsigned i, uint32_t c) const {
      if (_is2D) _seg.setPixelColorXY(int(i % _w), int(i / _w), c);
      else       _seg.setPixelColor(int(i), c);
    }
    // Calls f(i, phys, p) for every virtual pixel with an LED and sets the returned colour.
    // Pixels without LED are set to black. With skipBlack, black results leave the pixel untouched
    // (used by "trail" modes that fade the buffer before drawing).
    template <typename F> void each(F f, bool skipBlack = false) const {
      const uint16_t n = count();
      for (unsigned i = 0; i < _len; i++) {
        uint16_t ph = phys(i);
        if (ph == NO_LED || ph >= n) { if (!skipBlack) set(i, 0); continue; }
        uint32_t c = f(i, ph, get(ph));
        if (c || !skipBlack) set(i, c);
      }
    }
  private:
    const Segment& _seg;
    bool _is2D;
    unsigned _w, _len;
};

void registerEffects3d();   // fx_3d.cpp
void registerEffectsXmas(); // fx_xmas.cpp
void registerEffectsCalm(); // fx_calm.cpp
void registerEffectsRainbow(); // fx_rainbow.cpp

} // namespace layout3d
