// Host-side test: draws sample strings with the library into a bitmap and writes a PPM image.
#include <cstdio>
#include <vector>
#include "../src/WiMPArabic.h"
#include "../src/fonts/WiMPAr_Sans16.h"
#include "../src/fonts/WiMPAr_Sans22.h"
#include "../src/fonts/WiMPAr_Bold22.h"
#include "../src/fonts/WiMPAr_Bold30.h"

struct Fake {
  int W, H; std::vector<uint16_t> px;
  Fake(int w, int h) : W(w), H(h), px(w * h, 0) {}
  void drawPixel(int x, int y, uint16_t c) { if (x >= 0 && y >= 0 && x < W && y < H) px[y * W + x] = c; }
};

int main(int argc, char** argv) {
  const char* out = argc > 1 ? argv[1] : "host.ppm";
  const char* T[] = {
    "مصباح_نهاري", "مضخة عطلة", "جدول الإنارة الليلية", "لا إله إلا الله",
    "محطة الضخ 12", "Pump 1 مضخة", "I0.0", "عداد: 25 / 100", "(مرحبا) [تجربة]",
    "الساعة 12:30", "ء أ إ آ ؤ ئ ة ى", "كتابة وقراءة", "٠١٢٣ ٤٥٦٧", "نسبة 75%", "إيقاف التشغيل", "پ چ گ ک ی ژ",
    "الإثنين 2026-12-08", "فعّال", "Q0.3 متوقف", "المؤقت T1 = 5.0 ث"
  };
  const wimp_ar::Font* F[] = { &WIMP_AR_SANS22, &WIMP_AR_SANS16, &WIMP_AR_BOLD22, &WIMP_AR_BOLD30 };
  int nT = sizeof(T) / sizeof(T[0]);
  Fake g(480, 40 * nT + 20);
  for (auto& p : g.px) p = 0x18C3;   // dark bg
  int y = 6;
  for (int i = 0; i < nT; i++) {
    const wimp_ar::Font& f = *F[(i % 7 == 6) ? 2 : (i % 5 == 4 ? 1 : 0)];
    wimp_ar::drawText(g, f, 470, y, T[i], 0xFFFF, 0x18C3, wimp_ar::ALIGN_RIGHT);
    wimp_ar::drawText(g, WIMP_AR_SANS16, 8, y + 4, T[i], 0x07E0, 0x18C3, wimp_ar::ALIGN_LEFT, 0, wimp_ar::DIR_LTR);
    y += 40;
  }
  FILE* fp = fopen(out, "wb");
  fprintf(fp, "P6\n%d %d\n255\n", g.W, g.H);
  for (uint16_t c : g.px) { unsigned char rgb[3] = { (unsigned char)(((c >> 11) & 31) * 255 / 31), (unsigned char)(((c >> 5) & 63) * 255 / 63), (unsigned char)((c & 31) * 255 / 31) }; fwrite(rgb, 1, 3, fp); }
  fclose(fp);
  // print visual-order code points for inspection
  for (int i = 0; i < nT; i++) {
    wimp_ar::Layout L; wimp_ar::layout(WIMP_AR_SANS22, T[i], -1, wimp_ar::DIR_RTL, L);
    printf("%-28s w=%3d :", T[i], L.width);
    for (int k = 0; k < L.n; k++) printf(" %04X", L.cps[k]);
    printf("\n");
  }
  return 0;
}
