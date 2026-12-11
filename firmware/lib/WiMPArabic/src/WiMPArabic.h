// WiMPArabic - Arabic text for small TFT screens (ESP32 / any C++11 target).
//
// What it does, with no dependency on any graphics library:
//   1. decodes UTF-8,
//   2. joins the Arabic letters (initial / medial / final / isolated forms and the lam-alef ligatures),
//   3. orders mixed Arabic / Latin / numbers correctly (right-to-left paragraph, simplified Unicode bidi),
//   4. draws the result from an anti-aliased bitmap font, filling its own background (so old text is erased).
//
// Diacritics (fatha, damma, shadda ...) are skipped - fine for UI labels.
//
// Emoji (optional): colour emoji from a generated set (tools/gen_emoji.py), attached to a font:
//   #include <fonts/WiMPAr_Emoji22.h>
//   static const wimp_ar::Font BODY = wimp_ar::withEmoji(WIMP_AR_SANS22, WIMP_AR_EMOJI22);
//   wimp_ar::drawText(tft, BODY, ..., "مبروك 🎉❤️", ...);
//
// Usage:
//   #include <WiMPArabic.h>
//   #include <fonts/WiMPAr_Sans22.h>
//   wimp_ar::drawText(tft, WIMP_AR_SANS22, 235, 40, "مصباح_نهاري", 0xFFFF, 0x0000, wimp_ar::ALIGN_RIGHT);
//
// `tft` is any object with   void drawPixel(int32_t x, int32_t y, uint16_t rgb565)
// (LovyanGFX, TFT_eSPI, Adafruit_GFX ... all have it).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>

#ifndef PROGMEM
#define PROGMEM
#endif

#ifndef WIMP_AR_MAX_CHARS
#define WIMP_AR_MAX_CHARS 96      // longest text (in characters) handled in one call; extra characters are cut
#endif

namespace wimp_ar {

struct Glyph {                     // one drawable shape, 4-bit alpha bitmap
  uint16_t cp;                     // Unicode code point (presentation form for shaped Arabic)
  uint32_t off;                    // byte offset in the bitmap array
  uint8_t  w, h;                   // bitmap size
  int8_t   xo, yo;                 // left offset from the pen, top offset from the baseline (negative = above)
  uint8_t  adv;                    // advance width in pixels
};

// Colour emoji: RGB565 colour per pixel + 4-bit alpha (two pixels per byte), same metrics as Glyph.
// cp is the emoji code point; emoji above U+FFFF are stored as emojiKey(cp) (see below).
struct EmojiSet {
  const Glyph*    g;
  uint16_t        n;
  const uint16_t* color;           // g[i].off = index of the first pixel
  const uint8_t*  alpha;           // 4-bit, pixel index p -> byte p/2 (high nibble first)
};

struct Font {
  const Glyph*    g;
  uint16_t        n;
  const uint8_t*  bmp;
  uint8_t         ascent, descent; // box height = ascent + descent
  uint8_t         space;
  const EmojiSet* emoji;           // optional colour emoji (nullptr = none)
};

// A copy of `f` that also draws the emoji of `e`.
inline Font withEmoji(const Font& f, const EmojiSet& e) { Font r = f; r.emoji = &e; return r; }

// Emoji outside the 16-bit range (U+1F000..U+1FAFF) are kept internally in the private-use area E000..EAFF.
inline uint16_t emojiKey(uint32_t cp) {
  if (cp >= 0x1F000 && cp <= 0x1FAFF) return (uint16_t)(0xE000 + (cp - 0x1F000));
  return cp <= 0xFFFF ? (uint16_t)cp : 0xFFFD;
}

enum Align { ALIGN_LEFT = 0, ALIGN_CENTER = 1, ALIGN_RIGHT = 2 };
enum Dir   { DIR_RTL = 0, DIR_LTR = 1, DIR_AUTO = 2 };   // base direction of the text (default: right-to-left)

// ------------------------------------------------------------------ UTF-8
inline int decodeUtf8(const char* s, int len, uint16_t* out, int maxOut) {
  int n = 0, i = 0;
  if (len < 0) len = (int)strlen(s);
  while (i < len && n < maxOut) {
    uint8_t c = (uint8_t)s[i];
    uint32_t cp = 0xFFFD;
    int k = 1;
    if (c < 0x80) { cp = c; }
    else if ((c & 0xE0) == 0xC0 && i + 1 < len) { cp = ((c & 0x1F) << 6) | ((uint8_t)s[i + 1] & 0x3F); k = 2; }
    else if ((c & 0xF0) == 0xE0 && i + 2 < len) { cp = ((c & 0x0F) << 12) | (((uint8_t)s[i + 1] & 0x3F) << 6) | ((uint8_t)s[i + 2] & 0x3F); k = 3; }
    else if ((c & 0xF8) == 0xF0 && i + 3 < len) {
      k = 4;
      cp = ((uint32_t)(c & 0x07) << 18) | ((uint32_t)((uint8_t)s[i + 1] & 0x3F) << 12) |
           ((uint32_t)((uint8_t)s[i + 2] & 0x3F) << 6) | ((uint8_t)s[i + 3] & 0x3F);
      cp = emojiKey(cp);
    }
    i += k;
    if (cp > 0xFFFF) cp = 0xFFFD;
    out[n++] = (uint16_t)cp;
  }
  return n;
}

// ------------------------------------------------------------------ joining table
struct Forms { uint16_t base, iso, fin, ini, med; };   // 0 = no such form
static const Forms kForms[] = {
  {0x0621,0xFE80,0,0,0},
  {0x0622,0xFE81,0xFE82,0,0}, {0x0623,0xFE83,0xFE84,0,0}, {0x0624,0xFE85,0xFE86,0,0},
  {0x0625,0xFE87,0xFE88,0,0}, {0x0626,0xFE89,0xFE8A,0xFE8B,0xFE8C}, {0x0627,0xFE8D,0xFE8E,0,0},
  {0x0628,0xFE8F,0xFE90,0xFE91,0xFE92}, {0x0629,0xFE93,0xFE94,0,0},
  {0x062A,0xFE95,0xFE96,0xFE97,0xFE98}, {0x062B,0xFE99,0xFE9A,0xFE9B,0xFE9C},
  {0x062C,0xFE9D,0xFE9E,0xFE9F,0xFEA0}, {0x062D,0xFEA1,0xFEA2,0xFEA3,0xFEA4},
  {0x062E,0xFEA5,0xFEA6,0xFEA7,0xFEA8}, {0x062F,0xFEA9,0xFEAA,0,0}, {0x0630,0xFEAB,0xFEAC,0,0},
  {0x0631,0xFEAD,0xFEAE,0,0}, {0x0632,0xFEAF,0xFEB0,0,0},
  {0x0633,0xFEB1,0xFEB2,0xFEB3,0xFEB4}, {0x0634,0xFEB5,0xFEB6,0xFEB7,0xFEB8},
  {0x0635,0xFEB9,0xFEBA,0xFEBB,0xFEBC}, {0x0636,0xFEBD,0xFEBE,0xFEBF,0xFEC0},
  {0x0637,0xFEC1,0xFEC2,0xFEC3,0xFEC4}, {0x0638,0xFEC5,0xFEC6,0xFEC7,0xFEC8},
  {0x0639,0xFEC9,0xFECA,0xFECB,0xFECC}, {0x063A,0xFECD,0xFECE,0xFECF,0xFED0},
  {0x0640,0x0640,0x0640,0x0640,0x0640},
  {0x0641,0xFED1,0xFED2,0xFED3,0xFED4}, {0x0642,0xFED5,0xFED6,0xFED7,0xFED8},
  {0x0643,0xFED9,0xFEDA,0xFEDB,0xFEDC}, {0x0644,0xFEDD,0xFEDE,0xFEDF,0xFEE0},
  {0x0645,0xFEE1,0xFEE2,0xFEE3,0xFEE4}, {0x0646,0xFEE5,0xFEE6,0xFEE7,0xFEE8},
  {0x0647,0xFEE9,0xFEEA,0xFEEB,0xFEEC}, {0x0648,0xFEED,0xFEEE,0,0},
  {0x0649,0xFEEF,0xFEF0,0,0}, {0x064A,0xFEF1,0xFEF2,0xFEF3,0xFEF4},
  // Persian / Urdu extras
  {0x067E,0xFB56,0xFB57,0xFB58,0xFB59}, {0x0686,0xFB7A,0xFB7B,0xFB7C,0xFB7D},
  {0x0698,0xFB8A,0xFB8B,0,0}, {0x06A9,0xFB8E,0xFB8F,0xFB90,0xFB91},
  {0x06AF,0xFB92,0xFB93,0xFB94,0xFB95}, {0x06CC,0xFBFC,0xFBFD,0xFBFE,0xFBFF},
};
static const int kFormsN = (int)(sizeof(kForms) / sizeof(kForms[0]));

inline const Forms* formsOf(uint16_t cp) {
  if (cp < 0x0621 || cp > 0x06CC) return 0;
  for (int i = 0; i < kFormsN; i++) if (kForms[i].base == cp) return &kForms[i];
  return 0;
}

// lam + alef ligatures: alef variant -> {isolated, final}
inline bool lamAlef(uint16_t alef, uint16_t* iso, uint16_t* fin) {
  switch (alef) {
    case 0x0622: *iso = 0xFEF5; *fin = 0xFEF6; return true;
    case 0x0623: *iso = 0xFEF7; *fin = 0xFEF8; return true;
    case 0x0625: *iso = 0xFEF9; *fin = 0xFEFA; return true;
    case 0x0627: *iso = 0xFEFB; *fin = 0xFEFC; return true;
  }
  return false;
}

// ------------------------------------------------------------------ character classes (simplified bidi)
enum Cls : uint8_t { C_N = 0, C_L, C_R, C_EN, C_AN, C_CS, C_ET };

inline bool isMark(uint16_t c) {   // diacritics, joiners, emoji variation selectors and skin tones: skipped
  if (c == 0xFE0E || c == 0xFE0F || c == 0x20E3 || (c >= 0xE3FB && c <= 0xE3FF)) return true;
  return (c >= 0x064B && c <= 0x065F) || c == 0x0670 || (c >= 0x06D6 && c <= 0x06ED) || c == 0x200C || c == 0x200D || c == 0x200E || c == 0x200F;
}

inline Cls classOf(uint16_t c) {
  if (c >= '0' && c <= '9') return C_EN;
  if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')) return C_L;
  if ((c >= 0x0660 && c <= 0x0669) || (c >= 0x06F0 && c <= 0x06F9)) return C_AN;
  if (c == ',' || c == '.' || c == ':' || c == '/' || c == '-' || c == '+' || c == 0x060C) return C_CS;
  if (c == '%' || c == '$' || c == 0x066A || c == 0x00B0) return C_ET;
  if (c >= 0x0600 && c <= 0x06FF) { return (c == 0x061B || c == 0x061F || c == 0x066B || c == 0x066C || c == 0x066D) ? C_N : C_R; }
  if (c >= 0xFB50 && c <= 0xFEFF) return C_R;
  if (c >= 0x00C0 && c < 0x0600) return C_L;
  return C_N;
}

inline uint16_t mirrorOf(uint16_t c) {
  switch (c) {
    case '(': return ')'; case ')': return '('; case '[': return ']'; case ']': return '[';
    case '{': return '}'; case '}': return '{'; case '<': return '>'; case '>': return '<';
  }
  return c;
}

// ------------------------------------------------------------------ layout: UTF-8 -> glyph code points in visual (left to right) order
struct Layout {
  uint16_t cps[WIMP_AR_MAX_CHARS];
  int      n;
  int      width;
};

inline void shapeAndOrder(const char* utf8, int len, Dir dir, uint16_t* vis, int* nOut) {
  uint16_t src[WIMP_AR_MAX_CHARS];
  int ns = decodeUtf8(utf8, len, src, WIMP_AR_MAX_CHARS);

  // drop marks, normalise Persian digits to Arabic-Indic
  uint16_t u[WIMP_AR_MAX_CHARS];
  int nu = 0;
  for (int i = 0; i < ns; i++) {
    uint16_t c = src[i];
    if (isMark(c)) continue;
    if (c >= 0x06F0 && c <= 0x06F9) c = (uint16_t)(0x0660 + (c - 0x06F0));
    u[nu++] = c;
  }

  // shaping (logical order)
  uint16_t g[WIMP_AR_MAX_CHARS];   // glyph code point
  uint16_t o[WIMP_AR_MAX_CHARS];   // original code point (for class / mirroring)
  int ng = 0;
  for (int i = 0; i < nu; i++) {
    const Forms* f = formsOf(u[i]);
    if (!f) { g[ng] = u[i]; o[ng] = u[i]; ng++; continue; }
    const Forms* pf = (i > 0) ? formsOf(u[i - 1]) : 0;
    bool prevConn = pf && pf->ini != 0 && f->fin != 0;       // previous letter reaches toward us
    // lam + alef ligature
    uint16_t li, lf;
    if (u[i] == 0x0644 && i + 1 < nu && lamAlef(u[i + 1], &li, &lf)) {
      g[ng] = prevConn ? lf : li; o[ng] = 0x0644; ng++; i++;
      continue;
    }
    const Forms* nf = (i + 1 < nu) ? formsOf(u[i + 1]) : 0;
    bool nextConn = nf && f->ini != 0 && nf->fin != 0;       // we reach toward the next letter
    uint16_t pick;
    if (prevConn && nextConn) pick = f->med;
    else if (prevConn)        pick = f->fin;
    else if (nextConn)        pick = f->ini;
    else                      pick = f->iso;
    if (!pick) pick = f->iso;
    g[ng] = pick; o[ng] = u[i]; ng++;
  }

  // classes
  uint8_t cls[WIMP_AR_MAX_CHARS];
  for (int i = 0; i < ng; i++) cls[i] = classOf(o[i]);

  // paragraph direction
  int base = (dir == DIR_LTR) ? 0 : 1;
  if (dir == DIR_AUTO) {
    base = 0;
    for (int i = 0; i < ng; i++) { if (cls[i] == C_L) { base = 0; break; } if (cls[i] == C_R) { base = 1; break; } }
  }

  // weak types (Unicode bidi rules W2, W4, W5): digits after an Arabic letter are "Arabic numbers";
  // a separator between two numbers of the same kind joins them; % $ next to a European number join it.
  {
    int last = -1;
    for (int i = 0; i < ng; i++) {
      if (cls[i] == C_L || cls[i] == C_R) last = cls[i];
      else if (cls[i] == C_EN && last == C_R) cls[i] = C_AN;
    }
  }
  for (int i = 0; i < ng; i++) {
    if (cls[i] == C_CS && i > 0 && i + 1 < ng && cls[i - 1] == cls[i + 1]) {
      bool sign = (o[i] == '-' || o[i] == '+');             // these only join European numbers
      if (cls[i - 1] == C_EN || (cls[i - 1] == C_AN && !sign)) cls[i] = cls[i - 1];
    }
  }
  for (int i = 0; i < ng; i++) {
    if (cls[i] == C_ET) {
      bool nearNum = (i > 0 && cls[i - 1] == C_EN) || (i + 1 < ng && cls[i + 1] == C_EN);
      cls[i] = nearNum ? C_EN : C_N;
    } else if (cls[i] == C_CS) cls[i] = C_N;
  }
  // European numbers after Latin letters behave as Latin text
  {
    int last = base ? C_R : C_L;
    for (int i = 0; i < ng; i++) {
      if (cls[i] == C_L || cls[i] == C_R) last = cls[i];
      else if (cls[i] == C_EN && last == C_L) cls[i] = C_L;
    }
  }
  // neutrals take the direction of their neighbours when both agree, otherwise the paragraph direction
  uint8_t lvl[WIMP_AR_MAX_CHARS];
  uint8_t dirOf[WIMP_AR_MAX_CHARS];            // 0 = L-like, 1 = R-like (numbers count as R for neutral resolution)
  for (int i = 0; i < ng; i++) dirOf[i] = (cls[i] == C_L) ? 0 : 1;
  for (int i = 0; i < ng;) {
    if (cls[i] != C_N) { i++; continue; }
    int j = i;
    while (j < ng && cls[j] == C_N) j++;
    int left  = (i > 0)  ? dirOf[i - 1] : base;
    int right = (j < ng) ? dirOf[j]     : base;
    int d = (left == right) ? left : base;
    for (int k = i; k < j; k++) { dirOf[k] = (uint8_t)d; }
    i = j;
  }
  for (int i = 0; i < ng; i++) {
    int c = cls[i], l;
    if (c == C_N) l = base ? (dirOf[i] ? 1 : 2) : (dirOf[i] ? 1 : 0);
    else if (c == C_L) l = base ? 2 : 0;
    else if (c == C_R) l = 1;
    else l = 2;                                // EN / AN
    lvl[i] = (uint8_t)l;
  }

  // mirroring of brackets in right-to-left runs
  for (int i = 0; i < ng; i++) if ((lvl[i] & 1) && cls[i] == C_N) g[i] = mirrorOf(g[i]);

  // reorder: reverse every run at or above each level, from the highest level down to the lowest odd level
  int maxL = 0, minOdd = 99;
  for (int i = 0; i < ng; i++) { if (lvl[i] > maxL) maxL = lvl[i]; if ((lvl[i] & 1) && lvl[i] < minOdd) minOdd = lvl[i]; }
  for (int L = maxL; L >= minOdd && L >= 1; L--) {
    for (int i = 0; i < ng;) {
      if (lvl[i] < L) { i++; continue; }
      int j = i;
      while (j < ng && lvl[j] >= L) j++;
      for (int a = i, b = j - 1; a < b; a++, b--) {
        uint16_t t = g[a]; g[a] = g[b]; g[b] = t;
        uint8_t  m = lvl[a]; lvl[a] = lvl[b]; lvl[b] = m;
      }
      i = j;
    }
  }
  for (int i = 0; i < ng; i++) vis[i] = g[i];
  *nOut = ng;
}

inline const Glyph* findGlyph(const Font& f, uint16_t cp) {
  int lo = 0, hi = (int)f.n - 1;
  while (lo <= hi) {
    int mid = (lo + hi) >> 1;
    uint16_t c = f.g[mid].cp;
    if (c == cp) return &f.g[mid];
    if (c < cp) lo = mid + 1; else hi = mid - 1;
  }
  return 0;
}

inline const Glyph* findEmoji(const Font& f, uint16_t cp) {
  if (!f.emoji) return 0;
  int lo = 0, hi = (int)f.emoji->n - 1;
  while (lo <= hi) {
    int mid = (lo + hi) >> 1;
    uint16_t c = f.emoji->g[mid].cp;
    if (c == cp) return &f.emoji->g[mid];
    if (c < cp) lo = mid + 1; else hi = mid - 1;
  }
  return 0;
}

// advance of one glyph code point (emoji first, then the font, else a space)
inline int advanceOf(const Font& f, uint16_t cp) {
  const Glyph* e = findEmoji(f, cp);
  if (e) return e->adv;
  const Glyph* gl = findGlyph(f, cp);
  return gl ? gl->adv : f.space;
}

inline void layout(const Font& f, const char* utf8, int len, Dir dir, Layout& L) {
  shapeAndOrder(utf8, len, dir, L.cps, &L.n);
  int w = 0;
  for (int i = 0; i < L.n; i++) w += advanceOf(f, L.cps[i]);
  L.width = w;
}

// width in pixels of a text (without drawing)
inline int textWidth(const Font& f, const char* utf8, Dir dir = DIR_RTL) {
  Layout L; layout(f, utf8, -1, dir, L); return L.width;
}
inline int textHeight(const Font& f) { return f.ascent + f.descent; }

// ------------------------------------------------------------------ drawing
inline uint16_t blend565(uint16_t fg, uint16_t bg, int a /*0..15*/) {
  int fr = (fg >> 11) & 31, fgc = (fg >> 5) & 63, fb = fg & 31;
  int br = (bg >> 11) & 31, bgc = (bg >> 5) & 63, bb = bg & 31;
  int r = br + ((fr - br) * a + 7) / 15;
  int gg = bgc + ((fgc - bgc) * a + 7) / 15;
  int b = bb + ((fb - bb) * a + 7) / 15;
  return (uint16_t)((r << 11) | (gg << 5) | b);
}

// Renders the text into an 8-bit coverage map (0..15 per pixel), W x H, returns false when out of memory.
inline bool renderCoverage(const Font& f, const Layout& L, int W, int H, int pen, uint8_t* cov) {
  memset(cov, 0, (size_t)W * H);
  int baseline = f.ascent;
  for (int i = 0; i < L.n; i++) {
    const Glyph* gl = findGlyph(f, L.cps[i]);
    if (!gl || findEmoji(f, L.cps[i])) { pen += advanceOf(f, L.cps[i]); continue; }   // emoji are drawn in colour later
    int gx = pen + gl->xo, gy = baseline + gl->yo;
    for (int r = 0; r < gl->h; r++) {
      int py = gy + r;
      if (py < 0 || py >= H) continue;
      for (int c = 0; c < gl->w; c++) {
        int px = gx + c;
        if (px < 0 || px >= W) continue;
        uint32_t idx = (uint32_t)r * gl->w + c;
        uint8_t byte = f.bmp[gl->off + (idx >> 1)];
        uint8_t a = (idx & 1) ? (byte & 0x0F) : (byte >> 4);
        uint8_t* p = &cov[py * W + px];
        if (a > *p) *p = a;
      }
    }
    pen += gl->adv;
  }
  return true;
}

// Draws the colour emoji of a laid-out text over a box already painted with bg.
template <class Gfx>
void drawEmoji(Gfx& g, const Font& f, const Layout& L, int bx, int by, int W, int H, int pen, uint16_t bg) {
  int baseline = f.ascent;
  for (int i = 0; i < L.n; i++) {
    const Glyph* e = findEmoji(f, L.cps[i]);
    if (!e) { pen += advanceOf(f, L.cps[i]); continue; }
    int gx = pen + e->xo, gy = baseline + e->yo;
    for (int r = 0; r < e->h; r++) {
      int py = gy + r;
      if (py < 0 || py >= H) continue;
      for (int c = 0; c < e->w; c++) {
        int px = gx + c;
        if (px < 0 || px >= W) continue;
        uint32_t idx = e->off + (uint32_t)r * e->w + c;
        uint8_t byte = f.emoji->alpha[idx >> 1];
        uint8_t a = (idx & 1) ? (byte & 0x0F) : (byte >> 4);
        if (a) g.drawPixel(bx + px, by + py, a == 15 ? f.emoji->color[idx] : blend565(f.emoji->color[idx], bg, a));
      }
    }
    pen += e->adv;
  }
}

// Draws a text box. x,y = top-left corner of the box.
//   boxW == 0 : the box is exactly as wide as the text; x is the left edge / centre / right edge according to `al`.
//   boxW  > 0 : the box is [x, x+boxW); the text is aligned inside it and the whole box is painted with `bg`.
// Returns the width of the text in pixels (0 when out of memory).
template <class Gfx>
int drawText(Gfx& g, const Font& f, int x, int y, const char* utf8, uint16_t fg, uint16_t bg,
             Align al = ALIGN_LEFT, int boxW = 0, Dir dir = DIR_RTL) {
  Layout L;
  layout(f, utf8, -1, dir, L);
  int H = f.ascent + f.descent;
  int W = boxW > 0 ? boxW : L.width;
  if (W <= 0) return 0;
  int bx;
  if (boxW > 0) bx = x;
  else bx = (al == ALIGN_LEFT) ? x : (al == ALIGN_RIGHT ? x - W : x - W / 2);
  int pen = (al == ALIGN_LEFT) ? 0 : (al == ALIGN_RIGHT ? W - L.width : (W - L.width) / 2);
  uint8_t* cov = (uint8_t*)malloc((size_t)W * H);
  if (!cov) return 0;
  renderCoverage(f, L, W, H, pen, cov);
  uint16_t lut[16];
  for (int a = 0; a < 16; a++) lut[a] = blend565(fg, bg, a);
  for (int r = 0; r < H; r++)
    for (int c = 0; c < W; c++)
      g.drawPixel(bx + c, y + r, lut[cov[r * W + c]]);
  free(cov);
  if (f.emoji) drawEmoji(g, f, L, bx, y, W, H, pen, bg);
  return L.width;
}

// Picks the largest font (list ordered from largest to smallest) whose text fits in maxW pixels;
// when even the smallest does not fit, the smallest is returned.
inline const Font* pickFont(const Font* const* fonts, int nFonts, const char* utf8, int maxW, Dir dir = DIR_RTL) {
  for (int i = 0; i < nFonts; i++) if (textWidth(*fonts[i], utf8, dir) <= maxW) return fonts[i];
  return fonts[nFonts - 1];
}

// Like drawText with a box, but first chooses the largest font that fits the box width.
// Text that still does not fit is anchored at its starting side (right for Arabic) and clipped at the far end.
template <class Gfx>
int drawTextFit(Gfx& g, const Font* const* fonts, int nFonts, int x, int y, const char* utf8, uint16_t fg, uint16_t bg,
                Align al, int boxW, Dir dir = DIR_RTL) {
  const Font* f = pickFont(fonts, nFonts, utf8, boxW, dir);
  if (textWidth(*f, utf8, dir) > boxW) al = (dir == DIR_RTL) ? ALIGN_RIGHT : ALIGN_LEFT;
  return drawText(g, *f, x, y, utf8, fg, bg, al, boxW, dir);
}

}  // namespace wimp_ar
