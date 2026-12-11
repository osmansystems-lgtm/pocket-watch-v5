// Regression test of shaping + ordering (host).  Expected values were checked against a browser rendering.
#include <cstdio>
#include <cstring>
#include "../src/WiMPArabic.h"
static int fails = 0;
static void expect(const char* text, const uint16_t* exp, int n, wimp_ar::Dir d = wimp_ar::DIR_RTL) {
  uint16_t v[WIMP_AR_MAX_CHARS]; int m;
  wimp_ar::shapeAndOrder(text, -1, d, v, &m);
  bool ok = (m == n);
  for (int i = 0; ok && i < n; i++) ok = (v[i] == exp[i]);
  if (!ok) { fails++; printf("FAIL: %s\n  got:", text); for (int i = 0; i < m; i++) printf(" %04X", v[i]); printf("\n"); }
}
int main() {
  { uint16_t e[] = {0xFEF1,0xFEAD,0xFE8E,0xFEEC,0xFEE7,0x005F,0xFEA1,0xFE8E,0xFE92,0xFEBC,0xFEE3}; expect("مصباح_نهاري", e, 11); }
  { uint16_t e[] = {0xFE94,0xFEE0,0xFEC4,0xFECB,0x0020,0xFE94,0xFEA8,0xFEC0,0xFEE3}; expect("مضخة عطلة", e, 9); }
  { uint16_t e[] = {0xFEEA,0xFEE0,0xFEDF,0xFE8D}; expect("الله", e, 4); }
  { uint16_t e[] = {0xFEFB}; expect("لا", e, 1); }
  { uint16_t e[] = {0xFEFC,0xFEDB}; expect("كلا", e, 2); }                    // lam-alef joined to the previous letter
  { uint16_t e[] = {0x0028,0xFE94,0xFE91,0xFEAE,0xFEA0,0xFE97,0x0029}; expect("(تجربة)", e, 7); }   // mirrored brackets
  { uint16_t e[] = {0x0031,0x0032,0x003A,0x0033,0x0030,0x0020,0xFE94,0xFECB,0xFE8E,0xFEB4,0xFEDF,0xFE8D}; expect("الساعة 12:30", e, 12); }
  { uint16_t e[] = {0x0049,0x0030,0x002E,0x0030}; expect("I0.0", e, 4); }
  { uint16_t e[] = {0xFEEE,0xFEE4,0xFEA3,0xFE8D}; expect("احمو", e, 4); }      // alef does not join forward, waw joins backward only
  // marks are skipped
  { uint16_t e[] = {0xFEDE,0xFECC,0xFED3}; expect("فعّل", e, 3); }
  printf(fails ? "%d FAILED\n" : "all passed\n", fails);
  return fails ? 1 : 0;
}
