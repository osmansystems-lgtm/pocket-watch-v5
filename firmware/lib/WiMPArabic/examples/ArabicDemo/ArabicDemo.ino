// ArabicDemo - shows Arabic text on the E32R28T 2.8" ESP32 display (ILI9341, 240x320).
// Needs the "LovyanGFX" library (Library Manager).  The WiMPArabic library has no other requirement.
//
// If the screen stays white or black: check the panel type (ILI9341 vs the newer ST7789 version).
// If colours look wrong (blue <-> red) change RGB_ORDER; if they look inverted change INVERT.

#define LGFX_USE_V1
#include <LovyanGFX.hpp>
#include <WiMPArabic.h>
#include <fonts/WiMPAr_Sans16.h>
#include <fonts/WiMPAr_Sans22.h>
#include <fonts/WiMPAr_Bold22.h>
#include <fonts/WiMPAr_Bold30.h>

static const bool RGB_ORDER = false;
static const bool INVERT    = false;

class LGFX : public lgfx::LGFX_Device {
  lgfx::Panel_ILI9341 _panel;
  lgfx::Bus_SPI       _bus;
  lgfx::Light_PWM     _light;
public:
  LGFX() {
    { auto c = _bus.config();
      c.spi_host = SPI2_HOST; c.spi_mode = 0; c.freq_write = 40000000; c.freq_read = 16000000;
      c.spi_3wire = false; c.use_lock = true; c.dma_channel = SPI_DMA_CH_AUTO;
      c.pin_sclk = 14; c.pin_mosi = 13; c.pin_miso = 12; c.pin_dc = 2;
      _bus.config(c); _panel.setBus(&_bus); }
    { auto c = _panel.config();
      c.pin_cs = 15; c.pin_rst = -1; c.pin_busy = -1;
      c.panel_width = 240; c.panel_height = 320; c.offset_x = 0; c.offset_y = 0; c.offset_rotation = 0;
      c.readable = true; c.invert = INVERT; c.rgb_order = RGB_ORDER; c.dlen_16bit = false; c.bus_shared = false;
      _panel.config(c); }
    { auto c = _light.config();
      c.pin_bl = 21; c.invert = false; c.freq = 44100; c.pwm_channel = 7;
      _light.config(c); _panel.setLight(&_light); }
    setPanel(&_panel);
  }
};

static LGFX tft;
using namespace wimp_ar;

// font lists, largest first: drawTextFit picks the largest one that fits the box
static const Font* const TITLE_FONTS[] = { &WIMP_AR_BOLD30, &WIMP_AR_BOLD22, &WIMP_AR_SANS22, &WIMP_AR_SANS16 };
static const Font* const NAME_FONTS[]  = { &WIMP_AR_BOLD22, &WIMP_AR_SANS22, &WIMP_AR_SANS16 };

static uint16_t C(uint8_t r, uint8_t g, uint8_t b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }

void setup() {
  tft.init();
  tft.setRotation(0);                 // portrait, 240 x 320
  tft.setBrightness(200);
  const uint16_t BG = C(16, 20, 28), CARD = C(28, 36, 48), FG = C(240, 244, 250), ON = C(61, 220, 132), MUTED = C(152, 162, 179);
  tft.fillScreen(BG);

  // project name: right-aligned inside a full-width box (the box is repainted with the background colour)
  drawTextFit(tft, TITLE_FONTS, 4, 4, 10, "محطة الضخ الرئيسية", FG, BG, ALIGN_CENTER, 232);

  // two tiles like the HMI page
  const char* names[] = { "مصباح_نهاري", "مضخة عطلة" };
  const char* states[] = { "فعّال", "متوقف" };
  for (int i = 0; i < 2; i++) {
    int x = 6 + i * 118, y = 60;
    tft.fillRoundRect(x, y, 110, 70, 8, CARD);
    tft.drawRoundRect(x, y, 110, 70, 8, i == 0 ? ON : MUTED);
    drawTextFit(tft, NAME_FONTS, 3, x + 4, y + 10, names[i], FG, CARD, ALIGN_CENTER, 102);
    drawText(tft, WIMP_AR_SANS16, x + 4, y + 44, states[i], i == 0 ? ON : MUTED, CARD, ALIGN_CENTER, 102);
  }

  // mixed text, numbers and symbols
  drawText(tft, WIMP_AR_SANS22, 234, 150, "العداد: 25 / 100", FG, BG, ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS22, 234, 184, "Q0.1 متوقف", FG, BG, ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS22, 234, 218, "الساعة 12:30", FG, BG, ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS16, 234, 256, "لا إله إلا الله", MUTED, BG, ALIGN_RIGHT);
  drawText(tft, WIMP_AR_SANS16, 6, 290, "WiMP PLC", MUTED, BG, ALIGN_LEFT);
}

void loop() {}
