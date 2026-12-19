#include "layout3d.h"
#include <math.h>

// layout3d usermod: loads /layout3d.json (3D LED positions), applies modifiers (spin, tilt, mirror, ...)
// and registers the 3D / Christmas effects. See README.md.

namespace layout3d {

static constexpr uint16_t L3D_MAX_LEDS = 2048;     // hard cap (5 bytes per LED)
static constexpr size_t   L3D_MAX_FILE = 40000;    // max size of layout3d.json
static const char         LAYOUT_FILE[] PROGMEM = "/layout3d.json";

struct Raw { uint8_t x, y, z, a, r; };         // r/a precomputed relative to the trunk axis

// ---- layout data -----------------------------------------------------------------------------
static Raw*     g_pts = nullptr;
static uint16_t g_n = 0;
static bool     g_fromFile = false;
static char     g_shape[12] = "cone";
static float    g_rScale = 1.0f;               // 255 / largest radius (in 8-bit coordinate units)
static const char* g_error = nullptr;          // last load problem (PROGMEM-free literal)

// ---- modifiers -------------------------------------------------------------------------------
struct Modifiers {
  int16_t rotateSpeed  = 0;      // deg/s, 0 = off (negative = other direction)
  int16_t rotateOffset = 0;      // 0..359 deg
  int16_t tilt         = 0;      // 0..90 deg (around the x axis)
  bool    mirrorX      = false;
  bool    flipY        = false;
  int16_t centreX      = 0;      // -127..127, shifts the layout in x
  int16_t centreZ      = 0;      // -127..127, shifts the layout in z
};
static Modifiers g_mod;
static bool g_reloadRequested = false;

// ---- per-frame cache -------------------------------------------------------------------------
static uint32_t g_frameMs = 0xFFFFFFFFu;
static float    g_cs = 1.0f, g_sn = 0.0f;      // spin rotation
static float    g_ct = 1.0f, g_st = 0.0f;      // tilt rotation
static uint8_t  g_aOff = 0;                    // spin as angle offset (0..255)
static bool     g_tilted = false;

bool loaded()    { return g_fromFile && g_pts; }
uint16_t count() { return g_pts ? g_n : 0; }

void beginFrame() {
  uint32_t ms = millis();
  if (ms == g_frameMs) return;
  g_frameMs = ms;
  double deg = g_mod.rotateOffset;
  if (g_mod.rotateSpeed != 0) deg += fmod(double(g_mod.rotateSpeed) * (double(ms) / 1000.0), 360.0);
  deg = fmod(deg, 360.0); if (deg < 0) deg += 360.0;
  float rad = float(deg * (M_PI / 180.0));
  g_cs = cosf(rad); g_sn = sinf(rad);
  g_aOff = (uint8_t)lroundf(float(deg) * (256.0f / 360.0f));
  g_tilted = g_mod.tilt > 0;
  if (g_tilted) {
    float t = float(constrain(int(g_mod.tilt), 0, 90)) * float(M_PI / 180.0);
    g_ct = cosf(t); g_st = sinf(t);
  }
}

static inline uint8_t clamp8(float v) { return v < 0.0f ? 0 : (v > 255.0f ? 255 : (uint8_t)(v + 0.5f)); }

P get(uint16_t i) {
  P p = {0, 0, 0, 0, 0, 0};
  if (!g_pts || i >= g_n) return p;
  const Raw& q = g_pts[i];
  float dx = float(q.x) - 128.0f;
  float dz = float(q.z) - 128.0f;
  float y  = g_mod.flipY ? float(255 - q.y) : float(q.y);
  uint8_t a = q.a;
  if (g_mod.mirrorX) { dx = -dx; a = (uint8_t)(0 - a); }
  // spin about the vertical axis: a' = a + phi
  float rx = dx * g_cs + dz * g_sn;
  float rz = dz * g_cs - dx * g_sn;
  a += g_aOff;
  uint8_t r = q.r;
  uint8_t h = clamp8(y);
  if (g_tilted) {
    // tilt about the x axis through the middle of the tree, then recompute the derived values
    float yy = y - 128.0f;
    float ny = yy * g_ct - rz * g_st;
    float nz = yy * g_st + rz * g_ct;
    y = ny + 128.0f; rz = nz;
    h = clamp8(y);
    float ang = atan2f(rx, rz);                      // same convention as the layout tool: atan2(x, z)
    a = (uint8_t)(int)lroundf(ang * (256.0f / (2.0f * float(M_PI))));
    r = clamp8(sqrtf(rx * rx + rz * rz) * g_rScale);
  }
  p.x = clamp8(128.0f + rx + g_mod.centreX);
  p.z = clamp8(128.0f + rz + g_mod.centreZ);
  p.y = clamp8(y);
  p.h = h; p.a = a; p.r = r;
  return p;
}

uint16_t physicalIndexForSegmentPixel(const Segment& seg, unsigned i) {
  if (!seg.isActive()) return NO_LED;
  // Virtual canvas position, mirroring Segment::setPixelColor() / WS2812FX::blendSegment():
  // reverse is applied on the virtual canvas, then X/Y are swapped for transposed segments.
  unsigned vw, vh, x, y;
  if (seg.is2D()) {
    vw = Segment::vWidth(); vh = Segment::vHeight();
    if (vw == 0 || vh == 0) return NO_LED;
    x = i % vw; y = i / vw;
  } else if (Segment::maxHeight != 1 && seg.width() == 1 && seg.height() > 1) {
    // vertical 1D segment on a matrix set-up
    vw = 1; vh = seg.height();
    x = 0; y = i;
  } else {
    vw = seg.width(); vh = 1;
    x = i; y = 0;
  }
  if (x >= vw || y >= vh) return NO_LED;
  if (seg.reverse)   x = vw - 1 - x;
  if (seg.reverse_y) y = vh - 1 - y;
  if (seg.transpose && seg.is2D()) std::swap(x, y);
  if (x >= seg.width() || y >= seg.height()) return NO_LED;
  unsigned logical = (seg.startY + y) * Segment::maxWidth + seg.start + x;
  if (logical > 0xFFFE) return NO_LED;
  uint16_t phys = strip.getMappedPixelIndex((uint16_t)logical);
  return (phys >= strip.getLengthTotal()) ? NO_LED : phys;
}

// ---- loading ---------------------------------------------------------------------------------
static void freePoints() { d_free(g_pts); g_pts = nullptr; g_n = 0; }

// installs a new point set (takes ownership of pts), computes derived values
static void install(Raw* pts, uint16_t n, bool fromFile, const char* shape) {
  float maxR = 1.0f;
  for (uint16_t i = 0; i < n; i++) {
    float dx = float(pts[i].x) - 128.0f, dz = float(pts[i].z) - 128.0f;
    float rr = sqrtf(dx * dx + dz * dz);
    if (rr > maxR) maxR = rr;
  }
  for (uint16_t i = 0; i < n; i++) {
    float dx = float(pts[i].x) - 128.0f, dz = float(pts[i].z) - 128.0f;
    float ang = atan2f(dx, dz);
    if (ang < 0) ang += 2.0f * float(M_PI);
    pts[i].a = (uint8_t)((int)lroundf(ang * (256.0f / (2.0f * float(M_PI)))) & 0xFF);
    pts[i].r = clamp8(sqrtf(dx * dx + dz * dz) * 255.0f / maxR);
  }
  Raw* old = g_pts;
  g_pts = pts; g_n = n; g_fromFile = fromFile; g_rScale = 255.0f / maxR;
  strncpy(g_shape, shape, sizeof(g_shape) - 1); g_shape[sizeof(g_shape) - 1] = 0;
  d_free(old);
  g_frameMs = 0xFFFFFFFFu;
}

// Synthetic fallback: 7-turn spiral on a cone (LED 0 at the bottom).
static void buildSynthetic() {
  uint16_t n = strip.getLengthPhysical();
  if (n > L3D_MAX_LEDS) n = L3D_MAX_LEDS;
  if (n == 0) { freePoints(); g_fromFile = false; return; }
  Raw* pts = (Raw*)d_malloc(sizeof(Raw) * n);
  if (!pts) { g_error = "out of memory"; return; }
  for (uint16_t i = 0; i < n; i++) {
    float t = (n > 1) ? float(i) / float(n - 1) : 0.0f;
    float ang = -t * 7.0f * 2.0f * float(M_PI);
    float rad = 77.0f * (1.0f - 0.8f * t);          // ~0.3 of the height at the bottom, ~0.06 at the tip
    pts[i].x = clamp8(128.0f + rad * sinf(ang));
    pts[i].z = clamp8(128.0f + rad * cosf(ang));
    pts[i].y = clamp8(t * 255.0f);
  }
  install(pts, n, false, "cone");
}

// minimal parser: finds "key" in buf and returns pointer after the following ':' (or nullptr)
static const char* findKey(const char* buf, const char* key) {
  char pat[16];
  snprintf(pat, sizeof(pat), "\"%s\"", key);
  const char* p = strstr(buf, pat);
  if (!p) return nullptr;
  p += strlen(pat);
  while (*p == ' ' || *p == '\t' || *p == '\r' || *p == '\n') p++;
  if (*p != ':') return nullptr;
  return p + 1;
}

static bool loadFile() {
  g_error = nullptr;
  if (!WLED_FS.exists(FPSTR(LAYOUT_FILE))) return false;
  File f = WLED_FS.open(FPSTR(LAYOUT_FILE), "r");
  if (!f) { g_error = "cannot open file"; return false; }
  size_t sz = f.size();
  if (sz < 16 || sz > L3D_MAX_FILE) { f.close(); g_error = "invalid file size"; return false; }
  char* buf = (char*)d_malloc(sz + 1);
  if (!buf) { f.close(); g_error = "out of memory"; return false; }
  size_t got = f.read((uint8_t*)buf, sz);
  f.close();
  buf[got] = 0;

  bool ok = false;
  const char* xyz = findKey(buf, "xyz");
  const char* v = findKey(buf, "v");
  if (v && strtol(v, nullptr, 10) > 1) {
    g_error = "unsupported version";
  } else if (!xyz) {
    g_error = "no xyz array";
  } else {
    while (*xyz == ' ' || *xyz == '\n' || *xyz == '\r' || *xyz == '\t') xyz++;
    if (*xyz != '[') { g_error = "xyz is not an array"; }
    else {
      xyz++;
      // pass 1: count numbers
      size_t nums = 0;
      for (const char* p = xyz; *p && *p != ']';) {
        char* e;
        strtol(p, &e, 10);
        if (e == p) { p++; continue; }
        nums++; p = e;
      }
      uint16_t n = (uint16_t)min<size_t>(nums / 3, L3D_MAX_LEDS);
      const char* nk = findKey(buf, "n");
      if (nk) { long decl = strtol(nk, nullptr, 10); if (decl > 0 && decl < n) n = (uint16_t)decl; }
      if (n == 0) { g_error = "empty layout"; }
      else {
        Raw* pts = (Raw*)d_malloc(sizeof(Raw) * n);
        if (!pts) g_error = "out of memory";
        else {
          size_t k = 0;
          const char* p = xyz;
          while (*p && *p != ']' && k < size_t(n) * 3) {
            char* e;
            long val = strtol(p, &e, 10);
            if (e == p) { p++; continue; }
            p = e;
            uint8_t c = (uint8_t)constrain(val, 0L, 255L);
            Raw& r = pts[k / 3];
            switch (k % 3) { case 0: r.x = c; break; case 1: r.y = c; break; default: r.z = c; break; }
            k++;
          }
          char shape[12] = "cone";
          const char* sk = findKey(buf, "shape");
          if (sk) {
            while (*sk == ' ') sk++;
            if (*sk == '"') {
              sk++;
              size_t j = 0;
              while (*sk && *sk != '"' && j < sizeof(shape) - 1) shape[j++] = *sk++;
              shape[j] = 0;
            }
          }
          install(pts, n, true, shape);
          ok = true;
        }
      }
    }
  }
  d_free(buf);
  return ok;
}

static void reloadLayout() {
  if (!loadFile()) buildSynthetic();
}

// ---- usermod ---------------------------------------------------------------------------------
class Layout3dUsermod : public Usermod {
  public:
    void setup() override {
      registerEffects3d();
      registerEffectsXmas();
      registerEffectsCalm();
      registerEffectsRainbow();
      reloadLayout();   // LittleFS is already mounted here; synthetic fallback is rebuilt in loop() once the strip exists
    }

    void loop() override {
      if (g_reloadRequested) {
        g_reloadRequested = false;
        reloadLayout();
      } else if (!g_fromFile && g_n != min<uint16_t>(strip.getLengthPhysical(), L3D_MAX_LEDS)) {
        buildSynthetic();    // strip length changed (or not known yet at setup)
      }
    }

    void addToJsonInfo(JsonObject& root) override {
      JsonObject user = root["u"];
      if (user.isNull()) user = root.createNestedObject("u");
      JsonArray arr = user.createNestedArray(F("3D-Layout"));
      String s;
      if (g_fromFile && g_pts) {
        s = String(g_n);
        s += F(" LEDs geladen (");
        s += g_shape;
        s += ')';
        if (g_n != strip.getLengthPhysical()) {
          s += F(", Strip hat ");
          s += String(strip.getLengthPhysical());
          s += F(" LEDs");
        }
      } else {
        s = F("keine Layout-Datei, synthetischer Kegel");
        if (g_error) { s += F(" ["); s += g_error; s += ']'; }
      }
      arr.add(s);
    }

    void addToJsonState(JsonObject& root) override {
      JsonObject top = root.createNestedObject(F("layout3d"));
      writeModifiers(top);
    }

    void readFromJsonState(JsonObject& root) override {
      JsonObject top = root[F("layout3d")];
      if (top.isNull()) return;
      if (top[F("reload")] | false) g_reloadRequested = true;
      readModifiers(top);
    }

    void addToConfig(JsonObject& root) override {
      JsonObject top = root.createNestedObject(F("layout3d"));
      top[F("reload")] = false;
      writeModifiers(top);
    }

    bool readFromConfig(JsonObject& root) override {
      JsonObject top = root[F("layout3d")];
      if (top.isNull()) return false;
      bool reload = false;
      getJsonValue(top[F("reload")], reload, false);
      if (reload) g_reloadRequested = true;
      return readModifiers(top);
    }

    void appendConfigData() override {
      oappend(F("addInfo('layout3d:reload',1,'laedt /layout3d.json neu');"));
      oappend(F("addInfo('layout3d:rotateSpeed',1,'Grad/s, 0 = aus, negativ = andere Richtung');"));
      oappend(F("addInfo('layout3d:tilt',1,'0-90 Grad');"));
    }

  private:
    static void writeModifiers(JsonObject& top) {
      top[F("rotateSpeed")]  = g_mod.rotateSpeed;
      top[F("rotateOffset")] = g_mod.rotateOffset;
      top[F("tilt")]         = g_mod.tilt;
      top[F("mirrorX")]      = g_mod.mirrorX;
      top[F("flipY")]        = g_mod.flipY;
      top[F("centreX")]      = g_mod.centreX;
      top[F("centreZ")]      = g_mod.centreZ;
    }

    static bool readModifiers(JsonObject& top) {
      int rs = g_mod.rotateSpeed, ro = g_mod.rotateOffset, tl = g_mod.tilt, cx = g_mod.centreX, cz = g_mod.centreZ;
      bool ok = true;
      ok &= getJsonValue(top[F("rotateSpeed")],  rs, rs);
      ok &= getJsonValue(top[F("rotateOffset")], ro, ro);
      ok &= getJsonValue(top[F("tilt")],         tl, tl);
      ok &= getJsonValue(top[F("mirrorX")],      g_mod.mirrorX, g_mod.mirrorX);
      ok &= getJsonValue(top[F("flipY")],        g_mod.flipY, g_mod.flipY);
      ok &= getJsonValue(top[F("centreX")],      cx, cx);
      ok &= getJsonValue(top[F("centreZ")],      cz, cz);
      g_mod.rotateSpeed  = (int16_t)constrain(rs, -720, 720);
      g_mod.rotateOffset = (int16_t)(((ro % 360) + 360) % 360);
      g_mod.tilt         = (int16_t)constrain(tl, 0, 90);
      g_mod.centreX      = (int16_t)constrain(cx, -127, 127);
      g_mod.centreZ      = (int16_t)constrain(cz, -127, 127);
      g_frameMs = 0xFFFFFFFFu;
      return ok;
    }
};

static Layout3dUsermod layout3dUsermod;
REGISTER_USERMOD(layout3dUsermod);

} // namespace layout3d
