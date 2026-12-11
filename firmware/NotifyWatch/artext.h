// Arabic text helpers on top of WiMPArabic: fast drawing (one pushImage per line),
// word wrapping of long messages and shortening of long titles.
#pragma once
#include "board.h"
#include <WiMPArabic.h>

namespace ui {

using wimp_ar::Font;

// ---- drawing through a line buffer --------------------------------------
static const int LINE_W = 320, LINE_H = 40;
extern uint16_t gLineBuf[LINE_W * LINE_H];

struct BufGfx {
  uint16_t* b; int ox, oy, w, h;
  inline void drawPixel(int32_t x, int32_t y, uint16_t c) {
    x -= ox; y -= oy;
    if ((uint32_t)x < (uint32_t)w && (uint32_t)y < (uint32_t)h) b[y * w + x] = c;
  }
};

// first strong character decides the direction (Arabic -> right to left)
inline bool isRtl(const char* s, int len = -1) {
  uint16_t cp[48];
  int n = wimp_ar::decodeUtf8(s, len < 0 ? (int)strlen(s) : len, cp, 48);
  for (int i = 0; i < n; i++) {
    uint16_t c = cp[i];
    if ((c >= 0x0600 && c <= 0x06FF) || (c >= 0xFB50 && c <= 0xFEFF)) return true;
    if ((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= 0xC0 && c < 0x0600)) return false;
  }
  return true;
}

// Draws text in the box [x, x+w) x [y, y+fontHeight), painting the whole box with bg.
inline void text(LGFX& tft, int x, int y, int w, const Font& f, const char* s, uint16_t fg, uint16_t bg,
                 wimp_ar::Align al, wimp_ar::Dir dir) {
  int h = wimp_ar::textHeight(f);
  if (w > LINE_W) w = LINE_W;
  if (h > LINE_H) h = LINE_H;
  BufGfx g{gLineBuf, x, y, w, h};
  wimp_ar::drawText(g, f, x, y, s, fg, bg, al, w, dir);
  tft.pushImage(x, y, w, h, reinterpret_cast<const lgfx::rgb565_t*>(gLineBuf));
}

// Same, direction and alignment chosen from the text itself (Arabic -> right, English -> left).
inline void textAuto(LGFX& tft, int x, int y, int w, const Font& f, const char* s, uint16_t fg, uint16_t bg) {
  bool r = isRtl(s);
  text(tft, x, y, w, f, s, fg, bg, r ? wimp_ar::ALIGN_RIGHT : wimp_ar::ALIGN_LEFT, r ? wimp_ar::DIR_RTL : wimp_ar::DIR_LTR);
}

inline void textCenter(LGFX& tft, int x, int y, int w, const Font& f, const char* s, uint16_t fg, uint16_t bg) {
  bool r = isRtl(s);
  text(tft, x, y, w, f, s, fg, bg, wimp_ar::ALIGN_CENTER, r ? wimp_ar::DIR_RTL : wimp_ar::DIR_LTR);
}

// ---- measuring ----------------------------------------------------------
inline int cpCount(const char* s, int len) {
  int n = 0;
  for (int i = 0; i < len; i++) if (((uint8_t)s[i] & 0xC0) != 0x80) n++;
  return n;
}
inline int widthOf(const Font& f, const char* s, int len, wimp_ar::Dir dir) {
  wimp_ar::Layout L;
  wimp_ar::layout(f, s, len, dir, L);
  return L.width;
}
inline bool fits(const Font& f, const char* s, int len, int maxW, wimp_ar::Dir dir) {
  if (cpCount(s, len) > WIMP_AR_MAX_CHARS - 4) return false;
  return widthOf(f, s, len, dir) <= maxW;
}
inline int nextCp(const char* s, int i, int end) {
  i++;
  while (i < end && ((uint8_t)s[i] & 0xC0) == 0x80) i++;
  return i;
}

// ---- word wrap ----------------------------------------------------------
struct WLine { uint16_t off, len; bool rtl; };

// Splits a message into lines that fit maxW. Paragraph direction is detected per paragraph.
inline int wrap(const Font& f, const char* s, int maxW, WLine* out, int maxLines) {
  int n = 0, len = (int)strlen(s), p = 0;
  while (p <= len && n < maxLines) {
    int pe = p;
    while (pe < len && s[pe] != '\n') pe++;
    bool rtl = isRtl(s + p, pe - p);
    wimp_ar::Dir dir = rtl ? wimp_ar::DIR_RTL : wimp_ar::DIR_LTR;
    if (pe == p) {                       // empty line keeps the spacing of the message
      if (p < len) out[n++] = {(uint16_t)p, 0, rtl};
    }
    int q = p;
    while (q < pe && n < maxLines) {
      while (q < pe && s[q] == ' ') q++;
      if (q >= pe) break;
      int best = -1, r = q;
      while (r < pe) {
        int we = r;
        while (we < pe && s[we] != ' ') we++;
        if (fits(f, s + q, we - q, maxW, dir)) {
          best = we; r = we;
          while (r < pe && s[r] == ' ') r++;
        } else break;
      }
      if (best < 0) {                    // one very long word: cut it between letters
        int e = q, ok = -1;
        while (e < pe) {
          int ne = nextCp(s, e, pe);
          if (fits(f, s + q, ne - q, maxW, dir)) { ok = ne; e = ne; } else break;
        }
        best = ok > q ? ok : nextCp(s, q, pe);
      }
      out[n++] = {(uint16_t)q, (uint16_t)(best - q), rtl};
      q = best;
    }
    p = pe + 1;
  }
  return n;
}

// Copies the first line of s into out, shortened with ".." so it fits maxW pixels.
inline void ellipsize(const Font& f, const char* s, int maxW, char* out, int cap) {
  int len = 0;
  while (s[len] && s[len] != '\n' && len < cap - 4) len++;
  while (len > 0 && ((uint8_t)s[len] & 0xC0) == 0x80) len--;   // do not cut inside a letter
  wimp_ar::Dir dir = isRtl(s, len) ? wimp_ar::DIR_RTL : wimp_ar::DIR_LTR;
  bool cut = s[len] != 0 && s[len] != '\n';
  if (!cut && fits(f, s, len, maxW, dir)) { memcpy(out, s, len); out[len] = 0; return; }
  int dots = widthOf(f, "..", 2, dir);
  while (len > 0 && !fits(f, s, len, maxW - dots, dir)) {
    len--;
    while (len > 0 && ((uint8_t)s[len] & 0xC0) == 0x80) len--;
  }
  while (len > 0 && s[len - 1] == ' ') len--;
  memcpy(out, s, len);
  memcpy(out + len, "..", 3);
}

}  // namespace ui
