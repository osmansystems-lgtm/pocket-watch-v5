// Menu, settings, PIN lock, calculator, memory game, calls, WhatsApp / Messenger logs, call log,
// LED colours, weather and the About screen. Included once from app.cpp (uses its helpers and state).
#pragma once

static void calibrate(bool force);
static void applyRotation();

static void fmtWhen(uint32_t epoch, char* out, bool* latin) {   // "10:41", "أمس" or "3/12"
  *latin = true;
  if (!epoch || !timeKnown()) { strcpy(out, ""); return; }
  if (isToday(epoch)) { fmtHM(epoch, out); return; }
  if (isToday(epoch + 86400)) { strcpy(out, TR("أمس", "Yest.")); *latin = false; return; }
  struct tm t; localTm(epoch, &t); sprintf(out, "%d/%d", t.tm_mday, t.tm_mon + 1);
}
static void toggleSwitch(int x, int y, bool on) {
  tft.fillRoundRect(x, y, 46, 22, 11, on ? C_GREEN : C_CARD2);
  tft.fillCircle(on ? x + 35 : x + 11, y + 11, 8, C_WHITE);
}

// ======================================================================= PIN lock
enum PinMode { PM_UNLOCK, PM_OLD_THEN_NEW, PM_OLD_THEN_OFF, PM_NEW1, PM_NEW2 };
static PinMode gPinMode = PM_UNLOCK;
static char gPinBuf[5] = "", gPinFirst[5] = "";
static Screen gPinTarget = S_HOME, gPinCancel = S_HOME;
static uint32_t gPinTargetId = 0;
static uint8_t gPinFails = 0;
static uint32_t gPinBlockUntil = 0;
static const char* gPinMsg = "";
static uint16_t gPinMsgColor = 0;

enum : uint8_t { PIN_K0 = 220 /* .. 231 */ };
static const char* const PIN_KEYS[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "رجوع", "0", "مسح" };
static int pinKeyH() { return gPortrait ? 50 : 37; }
static int pinY0() { return gPortrait ? 112 : 90; }
static int pinDotsY() { return gPortrait ? 86 : 74; }

static void drawPinDots() {
  int n = strlen(gPinBuf), y = pinDotsY();
  for (int i = 0; i < 4; i++) {
    int cx = SW / 2 + (i - 1.5f) * 30;
    tft.fillCircle(cx, y, 9, C_BG);
    if (i < n) tft.fillCircle(cx, y, 8, C_GREEN); else tft.drawCircle(cx, y, 8, C_MUTED);
  }
}
static void drawPinMsg() { ui::textCenter(tft, 10, gPortrait ? 44 : 36, SW - 20, F_SMALL, gPinMsg, gPinMsgColor, C_BG); }

static void drawPin() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  const char* t = gPinMode == PM_UNLOCK ? TR("أدخل الرقم السري", "Enter PIN") :
                  (gPinMode == PM_NEW1 ? TR("رقم سري جديد (4 أرقام)", "New PIN (4 digits)") : (gPinMode == PM_NEW2 ? TR("أعد إدخال الرقم", "Enter it again") : TR("الرقم السري الحالي", "Current PIN")));
  header(t, C_YELLOW);
  drawPinMsg();
  drawPinDots();
  int kh = pinKeyH(), x0 = (SW - 222) / 2, y0 = pinY0();
  for (int i = 0; i < 12; i++) {
    int r = i / 3, c = i % 3, x = x0 + c * 74, y = y0 + r * kh;
    uint16_t bg = (i == 9 || i == 11) ? C_CARD2 : C_KEY;
    tft.fillRoundRect(x + 2, y + 2, 70, kh - 4, 6, bg);
    const Font& f = (i == 9 || i == 11) ? F_SMALL : F_BODY;
    const char* pk = i == 9 ? TR("رجوع", "Back") : (i == 11 ? TR("مسح", "Del") : PIN_KEYS[i]);
    ui::textCenter(tft, x + 4, y + (kh - textHeight(f)) / 2, 66, f, pk, C_FG, bg);
    addBtn(x, y, 74, kh, PIN_K0 + i);
  }
}

static void openPin(PinMode m, Screen target, Screen cancel, uint32_t id = 0) {
  gPinMode = m; gPinTarget = target; gPinCancel = cancel; gPinTargetId = id;
  gPinBuf[0] = 0; gPinMsg = ""; gPinMsgColor = C_MUTED;
  gScreen = S_PIN; drawPin();
}

static void goSettings() { go(S_SETTINGS); }
static void openAppLog(uint8_t app);
static void openChats(uint8_t app);
static uint8_t gLogApp = proto::APP_WHATSAPP;
static void openTarget(Screen s, uint32_t id) {
  if (s == S_DETAIL && id && findN(id)) openDetail(id, false);
  else if (s == S_APPLOG) openChats(gLogApp);         // WhatsApp / Messenger: the chats
  else go(s == S_DETAIL ? S_LIST : s);
}

// Opens a screen that shows messages or settings; asks for the PIN first when locked.
static void requireUnlock(Screen s, uint32_t id = 0) {
  if (gSet.lockOn && gLocked) openPin(PM_UNLOCK, s, (gScreen == S_PIN || gScreen == S_PEEK) ? S_HOME : gScreen, id);
  else openTarget(s, id);
}

static void pinEntered() {
  switch (gPinMode) {
    case PM_UNLOCK:
    case PM_OLD_THEN_NEW:
    case PM_OLD_THEN_OFF:
      if (strcmp(gPinBuf, gSet.pin) == 0) {
        gPinFails = 0;
        if (gPinMode == PM_UNLOCK) { gLocked = false; openTarget(gPinTarget, gPinTargetId); return; }
        if (gPinMode == PM_OLD_THEN_OFF) {
          gSet.lockOn = false; gLocked = false; saveSettings();
          goSettings(); toast(TR("تم إيقاف القفل", "Lock turned off"), C_GREEN); return;
        }
        gPinMode = PM_NEW1; gPinBuf[0] = 0; gPinMsg = ""; drawPin(); return;
      }
      gPinBuf[0] = 0;
      if (++gPinFails >= 5) { gPinBlockUntil = millis() + 30000; gPinFails = 0; gPinMsg = TR("محاولات كثيرة، انتظر 30 ثانية", "Too many tries, wait 30 s"); }
      else gPinMsg = TR("رقم خاطئ", "Wrong PIN");
      gPinMsgColor = C_RED; drawPinMsg(); drawPinDots();
      return;
    case PM_NEW1:
      strcpy(gPinFirst, gPinBuf); gPinBuf[0] = 0;
      gPinMode = PM_NEW2; gPinMsg = ""; drawPin(); return;
    case PM_NEW2:
      if (strcmp(gPinFirst, gPinBuf) == 0) {
        strcpy(gSet.pin, gPinBuf); gSet.lockOn = true; gLocked = false; saveSettings();
        goSettings(); toast(TR("تم حفظ الرقم السري", "PIN saved"), C_GREEN); return;
      }
      gPinMode = PM_NEW1; gPinBuf[0] = 0; gPinMsg = TR("غير متطابق، أعد المحاولة", "No match, try again"); gPinMsgColor = C_RED; drawPin();
      return;
  }
}

static void tapPin(int b) {
  if (b < PIN_K0 || b > PIN_K0 + 11) return;
  int k = b - PIN_K0;
  if (k == 9) { go(gPinCancel); return; }
  if ((int32_t)(millis() - gPinBlockUntil) < 0) return;
  int n = strlen(gPinBuf);
  if (k == 11) { if (n) gPinBuf[n - 1] = 0; drawPinDots(); return; }
  if (n >= 4) return;
  gPinBuf[n] = PIN_KEYS[k][0]; gPinBuf[n + 1] = 0;
  drawPinDots();
  if (n + 1 == 4) { delay(120); pinEntered(); }
}

// ======================================================================= MENU (12 icons)
enum : uint8_t { MENU_B0 = 130 /* .. 141 */ };
enum MenuKind : uint8_t { MK_EMOJI, MK_WA, MK_MSN };
struct MenuItem { MenuKind kind; uint32_t icon; const char* label; const char* en; };
static const MenuItem MENU[12] = {
  {MK_WA, 0, TR("واتساب", "WhatsApp"), "WhatsApp"}, {MK_MSN, 0, TR("ماسنجر", "Messenger"), "Messenger"}, {MK_EMOJI, 0x1F4DE, TR("المكالمات", "Calls"), "Calls"}, {MK_EMOJI, 0x1F514, "الإشعارات", "Alerts"},
  {MK_EMOJI, 0x1F324, TR("الطقس", "Weather"), "Weather"}, {MK_EMOJI, 0x1F4A1, TR("اللمبة", "LED"), "LED"}, {MK_EMOJI, 0x1F9EE, "الحاسبة", "Calculator"}, {MK_EMOJI, 0x1F3AE, TR("الألعاب", "Games"), "Games"},
  {MK_EMOJI, 0x2139, "عن الجهاز", "About"}, {MK_EMOJI, 0x1F319, "إطفاء", "Screen off"}, {MK_EMOJI, 0x1F512, "قفل", "Lock"}, {MK_EMOJI, 0x2699, "الإعدادات", "Settings"},
};
static int menuBadge(int i) {
  switch (i) {
    case 0: return appUnread(proto::APP_WHATSAPP);
    case 1: return appUnread(proto::APP_MESSENGER);
    case 2: return missedUnread(proto::APP_PHONE);
    case 3: return unreadCount();
  }
  return 0;
}
static void drawMenu() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("القائمة", "Menu"), C_BLUE);
  backButton();
  int cols = gPortrait ? 3 : 4, cw = SW / cols, ch = (SH - HEAD_H - 2) / (12 / cols);
  for (int i = 0; i < 12; i++) {
    int col = i % cols, row = i / cols;
    int x = SW - (col + 1) * cw, y = HEAD_H + 2 + row * ch;
    tft.fillRoundRect(x + 3, y + 3, cw - 6, ch - 6, 12, C_CARD);
    int cy = y + 3 + (ch - 6 - 22) / 2;
    if (MENU[i].kind == MK_WA) waIcon(x + cw / 2, cy, 19);
    else if (MENU[i].kind == MK_MSN) msnIcon(x + cw / 2, cy, 19);
    else emo(NW_ICONS40, x + cw / 2, cy, MENU[i].icon, C_CARD);
    if (gEn) drawLatin(x + cw / 2, y + ch - 14, MENU[i].en, C_FG, C_CARD, middle_center, &fonts::Font2);
    else ui::textCenter(tft, x + 4, y + ch - 25, cw - 8, F_SMALL, MENU[i].label, C_FG, C_CARD);
    int bdg = menuBadge(i);
    if (bdg) {
      char b[6]; snprintf(b, sizeof(b), "%d", bdg > 99 ? 99 : bdg);
      tft.fillCircle(x + cw - 16, y + 14, 9, C_RED);
      drawLatin(x + cw - 16, y + 14, b, C_WHITE, C_RED, middle_center);
    }
    addBtn(x, y, cw, ch, MENU_B0 + i);
  }
}

// ======================================================================= SETTINGS (two pages)
enum : uint8_t { SET_BR_DN = 142, SET_BR_UP, SET_OFF_DN, SET_OFF_UP, SET_LOCK, SET_PIN, SET_CAL, SET_MORE,   // 142..149
                 SET_ROT0 = 150 /* .. 153 */, SET_PEEK = 154, SET_H24 = 155, SET_H12 = 156, SET_LANG_AR = 157, SET_LANG_EN = 158 };
static const uint16_t OFF_OPTS[] = { 15, 30, 60, 120, 300, 0 };
static const char* const OFF_TXT[] = { "15 ثانية", "30 ثانية", "دقيقة", "دقيقتان", "5 دقائق", "أبداً" };
static const char* const OFF_TXT_EN[] = { "15 s", "30 s", "1 min", "2 min", "5 min", "Never" };
static int offIndex() { for (int i = 0; i < 6; i++) if (OFF_OPTS[i] == gSet.offSec) return i; return 1; }

static int setLabelW() { return gPortrait ? 84 : 100; }
static void settingRow(int y, const char* label) {
  tft.fillRoundRect(4, y, SW - 8, 40, 8, C_CARD);
  int lw = setLabelW();
  ui::text(tft, SW - lw - 8, y + 7, lw, F_SMALL, label, C_FG, C_CARD, ALIGN_RIGHT, DIR_RTL);
}
static void drawSettings() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("الإعدادات", "Settings"), C_BLUE);
  backButton();
  if (gPortrait) {
    // portrait: the label above, the controls on a full-width line under it
    int y = 38, barX = 56, barW = SW - 112;
    auto label = [&](const char* t) { ui::text(tft, 8, y, SW - 16, F_SMALL, t, C_MUTED, C_BG, ALIGN_RIGHT, DIR_RTL); y += 22; };
    label(TR("السطوع", "Brightness"));
    tft.fillRoundRect(4, y, SW - 8, 40, 8, C_CARD);
    button(6, y, 46, 40, "-", C_CARD2, C_FG, SET_BR_DN, F_BODY);
    button(SW - 52, y, 46, 40, "+", C_CARD2, C_FG, SET_BR_UP, F_BODY);
    tft.drawRoundRect(barX, y + 12, barW, 16, 6, C_MUTED);
    tft.fillRoundRect(barX + 2, y + 14, (barW - 4) * gSet.brightness / 255, 12, 5, C_YELLOW);
    y += 44;
    label(TR("إطفاء الشاشة بعد", "Screen off after"));
    tft.fillRoundRect(4, y, SW - 8, 40, 8, C_CARD);
    button(6, y, 46, 40, "-", C_CARD2, C_FG, SET_OFF_DN, F_BODY);
    button(SW - 52, y, 46, 40, "+", C_CARD2, C_FG, SET_OFF_UP, F_BODY);
    ui::textCenter(tft, barX, y + 9, barW, F_SMALL, (gEn ? OFF_TXT_EN : OFF_TXT)[offIndex()], C_FG, C_CARD);
    y += 44;
    label(TR("قفل الإشعارات", "Notification lock"));
    button(4, y, SW - 8, 40, gSet.lockOn ? TR("مفعّل برقم سري", "On (PIN)") : TR("متوقف", "Off"), gSet.lockOn ? C_GREEN : C_CARD2, gSet.lockOn ? C_BG : C_FG, SET_LOCK);
    y += 46;
    int bw = SW / 2;
    button(bw, y, bw, 40, TR("الرقم السري", "PIN"), C_CARD2, C_FG, SET_PIN);
    button(0, y, bw, 40, TR("معايرة اللمس", "Calibrate"), C_CARD2, C_FG, SET_CAL);
    y += 42;
    button(0, y, SW, 40, TR("المزيد: الاتجاه والوقت واللغة", "More: screen, clock, language"), C_BLUE, C_BG, SET_MORE);
    return;
  }
  int lw = setLabelW(), plusX = SW - lw - 60, barX = 56, barW = plusX - barX - 4;
  // brightness
  settingRow(40, TR("السطوع", "Brightness"));
  button(6, 40, 46, 40, "-", C_CARD2, C_FG, SET_BR_DN, F_BODY);
  button(plusX, 40, 46, 40, "+", C_CARD2, C_FG, SET_BR_UP, F_BODY);
  tft.drawRoundRect(barX, 52, barW, 16, 6, C_MUTED);
  tft.fillRoundRect(barX + 2, 54, (barW - 4) * gSet.brightness / 255, 12, 5, C_YELLOW);
  // screen timeout
  settingRow(84, TR("إطفاء الشاشة", "Screen off"));
  button(6, 84, 46, 40, "-", C_CARD2, C_FG, SET_OFF_DN, F_BODY);
  button(plusX, 84, 46, 40, "+", C_CARD2, C_FG, SET_OFF_UP, F_BODY);
  ui::textCenter(tft, barX, 91, barW, F_SMALL, (gEn ? OFF_TXT_EN : OFF_TXT)[offIndex()], C_FG, C_CARD);
  // lock
  settingRow(128, TR("قفل الإشعارات", "Lock"));
  button(6, 128, SW - lw - 14, 40, gSet.lockOn ? TR("مفعّل برقم سري", "On (PIN)") : TR("متوقف", "Off"), gSet.lockOn ? C_GREEN : C_CARD2, gSet.lockOn ? C_BG : C_FG, SET_LOCK);
  // pin / calibration / more
  int bw = SW / 3, y = 174;
  button(SW - bw, y, bw, 42, TR("الرقم السري", "PIN"), C_CARD2, C_FG, SET_PIN);
  button(SW - 2 * bw, y, bw, 42, TR("معايرة اللمس", "Calibrate"), C_CARD2, C_FG, SET_CAL);
  button(0, y, SW - 2 * bw, 42, TR("المزيد ...", "More ..."), C_BLUE, C_BG, SET_MORE);
}

static void tapSettings(int b) {
  switch (b) {
    case B_BACK: go(S_MENU); return;
    case SET_BR_DN: case SET_BR_UP: {
      int v = gSet.brightness + (b == SET_BR_UP ? 40 : -40);
      gSet.brightness = v < 30 ? 30 : (v > 255 ? 255 : v);
      bl::set(gSet.brightness); saveSettings(); drawSettings(); return;
    }
    case SET_OFF_DN: case SET_OFF_UP: {
      int i = offIndex() + (b == SET_OFF_UP ? 1 : -1);
      if (i < 0) i = 0;
      if (i > 5) i = 5;
      gSet.offSec = OFF_OPTS[i]; saveSettings(); drawSettings(); return;
    }
    case SET_LOCK:
      if (gSet.lockOn) openPin(PM_OLD_THEN_OFF, S_SETTINGS, S_SETTINGS);
      else openPin(PM_NEW1, S_SETTINGS, S_SETTINGS);
      return;
    case SET_PIN:
      if (gSet.lockOn) openPin(PM_OLD_THEN_NEW, S_SETTINGS, S_SETTINGS);
      else openPin(PM_NEW1, S_SETTINGS, S_SETTINGS);
      return;
    case SET_CAL: calibrate(true); drawSettings(); return;
    case SET_MORE: go(S_SETTINGS2); return;
  }
}

// page 2: screen direction + new-message light
static void orientGlyph(int cx, int cy, int rotIdx, bool sel) {
  bool land = rotIdx == 0 || rotIdx == 2; int w = land ? 30 : 22, h = land ? 22 : 30;
  uint16_t c = sel ? C_BLUE : C_MUTED;
  tft.drawRoundRect(cx - w / 2, cy - h / 2, w, h, 3, c); tft.drawRoundRect(cx - w / 2 + 1, cy - h / 2 + 1, w - 2, h - 2, 3, c);
  if (rotIdx < 2) tft.fillRect(cx - 5, cy - h / 2 + 4, 10, 3, c);     // a bar shows where the top is
  else tft.fillRect(cx - 5, cy + h / 2 - 7, 10, 3, c);
}
static void segButtons(int x, int y, int w, int h, const char* a, const char* b, bool second, uint8_t idA, uint8_t idB) {
  int bw = w / 2;   // a on the right, b on the left
  button(x + bw, y, w - bw, h, a, second ? C_CARD2 : C_BLUE, second ? C_FG : C_BG, idA);
  button(x, y, bw, h, b, second ? C_BLUE : C_CARD2, second ? C_BG : C_FG, idB);
}
static void settingLabel(int x, int y, int w, const char* t) {
  ui::text(tft, x, y, w, F_SMALL, t, C_FG, C_CARD, gEn ? ALIGN_LEFT : ALIGN_RIGHT, gEn ? DIR_LTR : DIR_RTL);
}
static void drawSettings2() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("الإعدادات 2", "Settings 2"), C_BLUE);
  backButton();
  int y = 40, ch = gPortrait ? 108 : 88;
  tft.fillRoundRect(4, y, SW - 8, ch, 8, C_CARD);
  settingLabel(gEn ? 12 : 60, y + 2, SW - 72, TR("اتجاه الشاشة", "Screen direction"));
  static const char* const N1[4] = { "أفقي", "رأسي", "أفقي", "رأسي" };
  static const char* const N2[4] = { "", "", "معكوس", "معكوس" };
  static const char* const E1[4] = { "Wide", "Tall", "Wide", "Tall" };
  static const char* const E2[4] = { "", "", "flipped", "flipped" };
  int cw = (SW - 12) / 4;
  for (int i = 0; i < 4; i++) {
    int x = SW - 6 - (i + 1) * cw, cx = x + cw / 2; bool sel = gSet.rot == i;
    uint16_t bg = sel ? C_CARD2 : C_CARD;
    const Font& f = F_SMALL;
    if (sel) tft.fillRoundRect(x + 1, y + 24, cw - 2, ch - 26, 8, C_CARD2);
    orientGlyph(cx, y + 41, i, sel);
    const char* l1 = gEn ? E1[i] : N1[i]; const char* l2 = gEn ? E2[i] : N2[i];
    if (gPortrait || !l2[0]) {
      ui::textCenter(tft, x + 1, y + 58, cw - 2, f, l1, sel ? C_FG : C_MUTED, bg);
      if (l2[0]) ui::textCenter(tft, x + 1, y + 80, cw - 2, f, l2, sel ? C_FG : C_MUTED, bg);
    } else {
      ui::textCenter(tft, x + 1, y + 58, cw - 2, f, gEn ? "Flipped" : "معكوس", sel ? C_FG : C_MUTED, bg);   // the picture shows which way
    }
    addBtn(x, y + 20, cw, ch - 20, SET_ROT0 + i);
  }
  y += ch + 4;
  tft.fillRoundRect(4, y, SW - 8, 40, 8, C_CARD);
  settingLabel(gEn ? 12 : 58, y + 8, SW - 72, TR("السحب لرؤية الإشعارات", gPortrait ? "Swipe up to see" : "Swipe up to see messages"));
  toggleSwitch(gEn ? SW - 54 : 8, y + 9, gSet.peek);
  addBtn(4, y, SW - 8, 40, SET_PEEK);
  y += 44;
  if (gPortrait) {
    int lw = 80, bw2 = SW - lw - 20;
    tft.fillRoundRect(4, y, SW - 8, 40, 8, C_CARD);
    settingLabel(gEn ? 10 : SW - lw - 8, y + 8, lw, TR("الوقت", "Clock"));
    segButtons(gEn ? lw + 12 : 8, y, bw2, 40, TR("24 ساعة", "24 h"), TR("12 ساعة", "12 h"), gSet.h12, SET_H24, SET_H12);
    y += 44;
    tft.fillRoundRect(4, y, SW - 8, 40, 8, C_CARD);
    settingLabel(gEn ? 10 : SW - lw - 8, y + 8, lw, TR("لغة القوائم", "Menus"));
    segButtons(gEn ? lw + 12 : 8, y, bw2, 40, "عربي", "English", gSet.en, SET_LANG_AR, SET_LANG_EN);
    y += 46;
    if (y + 24 < SH) ui::textCenter(tft, 4, y, SW - 8, F_SMALL, TR("زر BOOT يشغّل الشاشة ويطفئها", "BOOT button: screen on / off"), C_MUTED, C_BG);
  } else {
    int half = (SW - 12) / 2, lw = 52;
    // right half: clock, left half: language (mirrored in English)
    int xa = gEn ? 4 : 8 + half, xb = gEn ? 8 + half : 4;
    tft.fillRoundRect(xa, y, half, 40, 8, C_CARD);
    tft.fillRoundRect(xb, y, half, 40, 8, C_CARD);
    settingLabel(gEn ? xa + 6 : xa + half - lw - 4, y + 8, lw, TR("الوقت", "Clock"));
    segButtons(gEn ? xa + lw + 6 : xa + 2, y, half - lw - 8, 40, "24", "12", gSet.h12, SET_H24, SET_H12);
    settingLabel(gEn ? xb + 6 : xb + half - lw - 4, y + 8, lw, TR("اللغة", "Menus"));
    segButtons(gEn ? xb + lw + 6 : xb + 2, y, half - lw - 8, 40, "عربي", "EN", gSet.en, SET_LANG_AR, SET_LANG_EN);
  }
}
static void tapSettings2(int b) {
  if (b == B_BACK) { go(S_SETTINGS); return; }
  if (b >= SET_ROT0 && b < SET_ROT0 + 4) {
    if (gSet.rot == b - SET_ROT0) return;
    gSet.rot = b - SET_ROT0; saveSettings(); applyRotation(); drawSettings2(); return;
  }
  if (b == SET_PEEK) { gSet.peek = !gSet.peek; saveSettings(); drawSettings2(); }
  if (b == SET_H24 || b == SET_H12) { gSet.h12 = b == SET_H12; gH12 = gSet.h12; saveSettings(); drawSettings2(); }
  if (b == SET_LANG_AR || b == SET_LANG_EN) { gSet.en = b == SET_LANG_EN; gEn = gSet.en; saveSettings(); drawSettings2(); }
}

// ======================================================================= CALCULATOR
static char gCalcCur[18] = "";
static double gCalcAcc = 0;
static char gCalcOp = 0;
static bool gCalcEval = false, gCalcErr = false;
enum : uint8_t { CALC_K0 = 160 /* .. 179 */ };
static const char* const CALC_KEYS[20] = {
  "C", "DEL", "%", "/",
  "7", "8", "9", "*",
  "4", "5", "6", "-",
  "1", "2", "3", "+",
  "BACK", "0", ".", "=",
};
static int calcY0() { return gPortrait ? 78 : 58; }

static void fmtNum(double v, char* out, int cap) {
  snprintf(out, cap, "%.10g", v);
  if (strcmp(out, "-0") == 0) strcpy(out, "0");
}

static void drawOpSymbol(int cx, int cy, char op, uint16_t col) {
  switch (op) {
    case '+': tft.fillRect(cx - 9, cy - 2, 18, 4, col); tft.fillRect(cx - 2, cy - 9, 4, 18, col); break;
    case '-': tft.fillRect(cx - 9, cy - 2, 18, 4, col); break;
    case '*': tft.drawWideLine(cx - 7, cy - 7, cx + 7, cy + 7, 2, col); tft.drawWideLine(cx - 7, cy + 7, cx + 7, cy - 7, 2, col); break;
    case '/': tft.fillRect(cx - 9, cy - 2, 18, 4, col); tft.fillCircle(cx, cy - 8, 2, col); tft.fillCircle(cx, cy + 8, 2, col); break;
    case '=': tft.fillRect(cx - 9, cy - 6, 18, 4, col); tft.fillRect(cx - 9, cy + 3, 18, 4, col); break;
  }
}

static void drawCalcDisplay() {
  int h = calcY0() - 4;
  tft.fillRoundRect(4, 2, SW - 8, h, 8, C_CARD);
  char acc[24] = "";
  if (gCalcOp) { fmtNum(gCalcAcc, acc, sizeof(acc)); }
  if (acc[0]) {
    drawLatin(SW - 40, 6, acc, C_MUTED, C_CARD, top_right);
    drawOpSymbol(SW - 24, 13, gCalcOp, C_MUTED);
  }
  if (gCalcErr) { ui::text(tft, 10, h - 30, SW - 24, F_BODY, TR("خطأ", "Error"), C_RED, C_CARD, ALIGN_RIGHT, DIR_RTL); return; }
  char v[24];
  if (gCalcCur[0]) strlcpy(v, gCalcCur, sizeof(v));
  else if (gCalcOp) strcpy(v, "");
  else fmtNum(gCalcAcc, v, sizeof(v));
  tft.setFont(&fonts::FreeSansBold18pt7b); tft.setTextColor(C_FG, C_CARD); tft.setTextDatum(bottom_right);
  tft.drawString(v, SW - 12, h);
  tft.setFont(&fonts::Font2);
}

static void drawCalc() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  drawCalcDisplay();
  int kw = SW / 4, y0 = calcY0(), kh = (SH - y0) / 5;
  for (int i = 0; i < 20; i++) {
    int r = i / 4, c = i % 4, x = c * kw, y = y0 + r * kh;
    const char* k = CALC_KEYS[i];
    bool isOp = strchr("/*-+=", k[0]) && k[1] == 0;
    uint16_t bg = (k[0] == '=') ? C_GREEN : (isOp ? C_BLUE : (i < 4 || i == 16 ? C_CARD2 : C_KEY));
    tft.fillRoundRect(x + 2, y + 2, kw - 4, kh - 4, 6, bg);
    if (isOp) drawOpSymbol(x + kw / 2, y + kh / 2, k[0], C_BG);
    else if (!strcmp(k, "DEL")) ui::textCenter(tft, x + 4, y + (kh - textHeight(F_SMALL)) / 2, kw - 8, F_SMALL, TR("مسح", "Del"), C_YELLOW, bg);
    else if (!strcmp(k, "BACK")) ui::textCenter(tft, x + 4, y + (kh - textHeight(F_SMALL)) / 2, kw - 8, F_SMALL, TR("رجوع", "Back"), C_FG, bg);
    else {
      tft.setFont(&fonts::FreeSans12pt7b); tft.setTextColor(k[0] == 'C' ? C_RED : C_FG, bg); tft.setTextDatum(middle_center);
      tft.drawString(k, x + kw / 2, y + kh / 2 + 1);
      tft.setFont(&fonts::Font2);
    }
    addBtn(x, y, kw, kh, CALC_K0 + i);
  }
}

static double calcApply(double a, double b, char op, bool* err) {
  switch (op) {
    case '+': return a + b;
    case '-': return a - b;
    case '*': return a * b;
    case '/': if (b == 0) { *err = true; return 0; } return a / b;
  }
  return b;
}

static void tapCalc(int b) {
  if (b < CALC_K0 || b >= CALC_K0 + 20) return;
  const char* k = CALC_KEYS[b - CALC_K0];
  if (!strcmp(k, "BACK")) { go(S_MENU); return; }
  if (!strcmp(k, "C") || gCalcErr) { gCalcCur[0] = 0; gCalcAcc = 0; gCalcOp = 0; gCalcErr = false; gCalcEval = false; if (!strcmp(k, "C")) { drawCalcDisplay(); return; } }
  int n = strlen(gCalcCur);
  if (k[0] >= '0' && k[0] <= '9') {
    if (gCalcEval) { gCalcCur[0] = 0; n = 0; gCalcEval = false; }
    if (n == 1 && gCalcCur[0] == '0') n = 0;
    if (n < 14) { gCalcCur[n] = k[0]; gCalcCur[n + 1] = 0; }
  } else if (k[0] == '.') {
    if (gCalcEval) { gCalcCur[0] = 0; n = 0; gCalcEval = false; }
    if (!strchr(gCalcCur, '.')) { if (!n) strcpy(gCalcCur, "0."); else if (n < 14) strcat(gCalcCur, "."); }
  } else if (!strcmp(k, "DEL")) {
    if (n) gCalcCur[n - 1] = 0;
  } else if (k[0] == '%') {
    if (n) { fmtNum(atof(gCalcCur) / 100.0, gCalcCur, sizeof(gCalcCur)); }
  } else if (k[0] == '=') {
    if (gCalcOp && n) {
      double r = calcApply(gCalcAcc, atof(gCalcCur), gCalcOp, &gCalcErr);
      fmtNum(r, gCalcCur, sizeof(gCalcCur)); gCalcOp = 0; gCalcAcc = r; gCalcEval = true;
    }
  } else {   // operator
    if (n) {
      gCalcAcc = gCalcOp ? calcApply(gCalcAcc, atof(gCalcCur), gCalcOp, &gCalcErr) : atof(gCalcCur);
      gCalcCur[0] = 0;
    }
    gCalcOp = k[0]; gCalcEval = false;
  }
  drawCalcDisplay();
}

// ======================================================================= MEMORY (find the pairs)
static const char* const MEM_EMOJI[8] = { "🌹", "⭐", "🎉", "🔥", "❤️", "🍕", "🐱", "⚽" };
static uint8_t gMemVal[16];
static bool gMemUp[16], gMemDone[16];
static int gMemFirst = -1, gMemSecond = -1, gMemMoves = 0, gMemPairs = 0;
static uint32_t gMemHideAt = 0;
enum : uint8_t { MEM_C0 = 200, MEM_NEW = 216 };

static void memNew() {
  for (int i = 0; i < 16; i++) { gMemVal[i] = i / 2; gMemUp[i] = gMemDone[i] = false; }
  for (int i = 15; i > 0; i--) { int j = esp_random() % (i + 1); uint8_t t = gMemVal[i]; gMemVal[i] = gMemVal[j]; gMemVal[j] = t; }
  gMemFirst = gMemSecond = -1; gMemMoves = gMemPairs = 0; gMemHideAt = 0;
}
static void memCellRect(int i, int* x, int* y, int* w, int* h) {
  if (gPortrait) { *w = 57; *h = 57; *x = (SW - 228) / 2 + (i % 4) * 57; *y = 40 + (i / 4) * 57; }
  else { *w = 57; *h = 50; *x = 6 + (i % 4) * 57; *y = 38 + (i / 4) * 50; }
}
static void drawMemCard(int i) {
  int x, y, w, h; memCellRect(i, &x, &y, &w, &h);
  bool up = gMemUp[i] || gMemDone[i];
  uint16_t bg = up ? (gMemDone[i] ? rgb(30, 70, 50) : C_CARD2) : C_BLUE;
  tft.fillRoundRect(x + 2, y + 2, w - 4, h - 4, 8, bg);
  ui::textCenter(tft, x + 4, y + 2 + (h - 4 - textHeight(F_BODY)) / 2, w - 8, F_BODY, up ? MEM_EMOJI[gMemVal[i]] : "؟", up ? C_FG : C_BG, bg);
}
static void drawMemPanel() {
  char b[40];
  if (gPortrait) {
    int y = 272;
    tft.fillRect(100, y, SW - 100, SH - y, C_BG);
    snprintf(b, sizeof(b), TR("محاولات %d  أزواج %d/8", "Tries %d  pairs %d/8"), gMemMoves, gMemPairs);
    ui::textCenter(tft, 100, y + 2, SW - 104, F_SMALL, b, C_FG, C_BG);
    if (gMemPairs == 8) ui::textCenter(tft, 100, y + 24, SW - 104, F_SMALL, TR("أحسنت 🎉", "Well done 🎉"), C_YELLOW, C_BG);
    else if (gSet.memBest) { snprintf(b, sizeof(b), TR("الأفضل %d", "Best %d"), gSet.memBest); ui::textCenter(tft, 100, y + 24, SW - 104, F_SMALL, b, C_MUTED, C_BG); }
    return;
  }
  tft.fillRect(236, 36, SW - 236, 152, C_BG);
  snprintf(b, sizeof(b), TR("محاولات %d", "Tries %d"), gMemMoves); ui::textCenter(tft, 236, 46, 82, F_SMALL, b, C_FG, C_BG);
  snprintf(b, sizeof(b), TR("أزواج %d/8", "Pairs %d/8"), gMemPairs); ui::textCenter(tft, 236, 74, 82, F_SMALL, b, C_GREEN, C_BG);
  if (gSet.memBest) { snprintf(b, sizeof(b), TR("الأفضل %d", "Best %d"), gSet.memBest); ui::textCenter(tft, 236, 102, 82, F_SMALL, b, C_MUTED, C_BG); }
  if (gMemPairs == 8) ui::textCenter(tft, 236, 134, 82, F_BODY, TR("أحسنت 🎉", "Well done 🎉"), C_YELLOW, C_BG);
}
static void drawMemory() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("الذاكرة", "Memory"), C_YELLOW);
  backButton();
  for (int i = 0; i < 16; i++) { int x, y, w, h; memCellRect(i, &x, &y, &w, &h); drawMemCard(i); addBtn(x, y, w, h, MEM_C0 + i); }
  drawMemPanel();
  if (gPortrait) button(4, 272, 92, 44, TR("جديدة", "New"), C_CARD2, C_FG, MEM_NEW);
  else button(238, 192, 80, 44, TR("جديدة", "New"), C_CARD2, C_FG, MEM_NEW);
}
static void memTick() {
  if (gScreen != S_MEMORY || !gMemHideAt || (int32_t)(millis() - gMemHideAt) < 0) return;
  gMemHideAt = 0;
  gMemUp[gMemFirst] = gMemUp[gMemSecond] = false;
  drawMemCard(gMemFirst); drawMemCard(gMemSecond);
  gMemFirst = gMemSecond = -1;
}
static void tapMemory(int b) {
  if (b == B_BACK) { go(S_GAMES); return; }
  if (b == MEM_NEW) { memNew(); drawMemory(); return; }
  if (b < MEM_C0 || b > MEM_C0 + 15 || gMemHideAt) return;
  int i = b - MEM_C0;
  if (gMemUp[i] || gMemDone[i]) return;
  gMemUp[i] = true; drawMemCard(i);
  if (gMemFirst < 0) { gMemFirst = i; return; }
  gMemSecond = i; gMemMoves++;
  if (gMemVal[gMemFirst] == gMemVal[gMemSecond]) {
    gMemDone[gMemFirst] = gMemDone[gMemSecond] = true; gMemPairs++;
    drawMemCard(gMemFirst); drawMemCard(gMemSecond);
    gMemFirst = gMemSecond = -1;
    if (gMemPairs == 8 && (gSet.memBest == 0 || gMemMoves < gSet.memBest)) { gSet.memBest = gMemMoves; saveScores(); }
  } else gMemHideAt = millis() + 800;
  drawMemPanel();
}

// ======================================================================= INCOMING CALL
static bool gCallActive = false;
static uint8_t gCallFlags = 0;
static char gCallName[80] = "", gCallNumber[40] = "", gCallApp[32] = "";
static Screen gCallPrev = S_HOME;
enum : uint8_t { CALL_B_MUTE = 240, CALL_B_REJECT, CALL_B_ANSWER };

static void callButton(int cx, int cy, uint16_t c, uint32_t icon, const char* label, uint8_t id) {
  tft.fillCircle(cx, cy, 27, c);
  if (icon) emo(NW_ICONS40, cx, cy, icon, c);
  else tft.fillRoundRect(cx - 13, cy - 3, 26, 7, 3, C_WHITE);       // reject: a white bar
  ui::textCenter(tft, cx - 50, cy + 30, 100, F_SMALL, label, C_FG, C_BG);
  addBtn(cx - 40, cy - 34, 80, 90, id);
}
static uint8_t gCallState = 0;                   // proto::CS_*
static uint8_t gCallShownState = 0;
static uint32_t gCallStart = 0;                  // millis() when the call was picked up
static void drawCallTimer() {
  if (gCallState != proto::CS_ACTIVE) return;
  int y = gPortrait ? 196 : 18, x = gPortrait ? SW / 2 : SW - 40;    // landscape: top right corner
  uint32_t s = (millis() - gCallStart) / 1000;
  char b[16]; snprintf(b, sizeof(b), "%02u:%02u", (unsigned)(s / 60), (unsigned)(s % 60));
  tft.fillRect(x - 38, y - 12, 76, 24, C_BG);
  drawLatin(x, y, b, C_GREEN, C_BG, middle_center, &fonts::Font4);
}
static bool callBannerActive() { return gCallActive && (gCallState == proto::CS_ACTIVE || gCallState == proto::CS_DIALING); }
// small green handset at the left of the home status line during a call: touch it to go back to the call
static void drawCallBanner() {
  tft.fillCircle(21, 17, 15, C_GREEN);
  emo(NW_SM22, 21, 17, 0x1F4DE, C_GREEN);
}
static void drawCall() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  int top = gPortrait ? 10 : 6, ay = gPortrait ? 80 : 56, ar = gPortrait ? 34 : 26;
  char t[64];
  if (gCallState == proto::CS_DIALING) snprintf(t, sizeof(t), TR("جارٍ الاتصال... - %s", "Calling... - %s"), gCallApp);
  else if (gCallState == proto::CS_ACTIVE) snprintf(t, sizeof(t), TR("مكالمة جارية - %s", "In call - %s"), gCallApp);
  else snprintf(t, sizeof(t), TR("مكالمة واردة - %s", "Incoming call - %s"), gCallApp);
  bool inCall = gCallState == proto::CS_DIALING || gCallState == proto::CS_ACTIVE;
  int tx = inCall ? 78 : 6, tw = inCall ? (gPortrait ? SW - 84 : SW - 170) : SW - 12;
  ui::textCenter(tft, tx, top, tw, F_SMALL, t, C_MUTED, C_BG);
  const char* who = gCallName[0] ? gCallName : gCallNumber;
  tft.fillCircle(SW / 2, ay, ar, C_CARD2);
  char first[8] = "";
  if (who[0]) { int l = 1; uint8_t c0 = (uint8_t)who[0]; if (c0 >= 0xF0) l = 4; else if (c0 >= 0xE0) l = 3; else if (c0 >= 0xC0) l = 2; memcpy(first, who, l); first[l] = 0; }
  if (first[0] == '+' || (first[0] >= '0' && first[0] <= '9')) emo(NW_SM22, SW / 2, ay, 0x1F4DE, C_CARD2);
  else ui::textCenter(tft, SW / 2 - ar, ay - 15, 2 * ar, F_TITLE, first, C_FG, C_CARD2);
  int ny = ay + ar + 6;
  char name[96]; ui::ellipsize(F_TITLE, who, SW - 20, name, sizeof(name));
  ui::textCenter(tft, 10, ny, SW - 20, F_TITLE, name, C_FG, C_BG);
  if (gCallNumber[0] && strcmp(gCallNumber, who)) drawLatin(SW / 2, ny + 38, gCallNumber, C_FG, C_BG, top_center, &fonts::Font4);
  int by = gPortrait ? 238 : 178, side = gPortrait ? 44 : 60;
  if (gCallState == proto::CS_DIALING || gCallState == proto::CS_ACTIVE) {
    drawCallTimer();
    callButton(SW / 2, by, C_RED, 0, TR("إنهاء", "End"), CALL_B_REJECT);
    // back to the watch while the call goes on (a green bar on the home screen brings you back here)
    button(2, 0, 72, HEAD_H, TR("رجوع", "Back"), C_CARD2, C_FG, B_BACK);
    return;
  }
  bool muted = gCallFlags & proto::CF_MUTED;
  if (gCallFlags & proto::CF_CAN_REJECT) callButton(SW - side, by, C_RED, 0, TR("رفض", "Decline"), CALL_B_REJECT);
  if (gCallFlags & proto::CF_CAN_MUTE) callButton(SW / 2, by, muted ? C_CARD2 : C_YELLOW, 0x1F515, muted ? TR("تم الكتم", "Muted") : TR("كتم الجرس", "Mute"), CALL_B_MUTE);
  if (gCallFlags & proto::CF_CAN_ANSWER) callButton(side, by, C_GREEN, 0x1F4DE, TR("رد", "Reply"), CALL_B_ANSWER);
}

static void onCallFrame(const uint8_t* d, uint32_t len) {
  if (len < 2) return;
  uint8_t state = d[0];
  if (state == 0) {
    if (!gCallActive) return;
    gCallActive = false; led(false, false, false);
    gScreen = gCallPrev; redraw();
    return;
  }
  if (state == proto::CS_ACTIVE && gCallState != proto::CS_ACTIVE) gCallStart = millis();
  gCallState = state;
  gCallFlags = d[1];
  const char* s[3] = {"", "", ""};
  const char* p = (const char*)d + 2; const char* end = (const char*)d + len;
  for (int i = 0; i < 3 && p < end; i++) { s[i] = p; while (p < end && *p) p++; p++; }
  strlcpy(gCallName, s[0], sizeof(gCallName));
  strlcpy(gCallNumber, s[1], sizeof(gCallNumber));
  strlcpy(gCallApp, s[2][0] ? s[2] : TR("الهاتف", "Phone"), sizeof(gCallApp));
  if (!gCallActive) {
    pauseGames();
    gCallPrev = (gScreen == S_CALL || gScreen == S_PEEK) ? S_HOME : gScreen;
    gCallActive = true;
  }
  bool sameState = gCallActive && state == gCallShownState;
  gCallShownState = state;
  if (sameState && gScreen != S_CALL) { if (gScreen == S_HOME) drawHomeStatus(); return; }   // the user left the call screen: stay there
  gPeekDim = false;
  wake();
  bl::set(gSet.brightness);
  gScreen = S_CALL;
  drawCall();
}

static void dialNumber(const char* num, const char* name) {
  size_t n = strlen(num);
  if (!ble::sendFrame(proto::W_DIAL, (const uint8_t*)num, n + 1)) { toast(TR("الهاتف غير متصل", "Phone not connected"), C_RED); return; }
  char b[80]; snprintf(b, sizeof(b), TR("جارٍ الاتصال بـ %s", "Calling %s"), name && name[0] ? name : num);
  toast(b, C_GREEN);
}
static void tapCall(int b) {
  if (b == B_BACK) { go(gCallPrev == S_CALL || gCallPrev == S_PEEK ? S_HOME : gCallPrev); return; }
  uint8_t a = 0;
  if (b == CALL_B_MUTE && !(gCallFlags & proto::CF_MUTED)) a = proto::CALL_MUTE;
  if (b == CALL_B_REJECT) a = proto::CALL_REJECT;
  if (b == CALL_B_ANSWER) a = proto::CALL_ANSWER;
  if (!a) return;
  if (!ble::sendFrame(proto::W_CALL, &a, 1)) { toast(TR("الهاتف غير متصل", "Phone not connected"), C_RED); return; }
  if (a == proto::CALL_REJECT) toast(gCallState == proto::CS_RINGING ? TR("جارٍ رفض المكالمة...", "Declining...") : TR("جارٍ إنهاء المكالمة...", "Ending call..."), C_RED);
  if (a == proto::CALL_ANSWER) toast(TR("جارٍ الرد...", "Answering..."), C_GREEN);
}

static void callTick() {
  if (!gCallActive) return;
  if (gCallState == proto::CS_RINGING) { gLastActivity = millis(); bool on = (millis() / 400) % 2; led(on, on, false); return; }
  static uint32_t lastSec = 0;
  uint32_t sec = millis() / 1000;
  if (sec != lastSec) {
    lastSec = sec; led(false, false, false);
    if (gPower != P_ON) return;
    if (gScreen == S_CALL) drawCallTimer();
  }
}

// ======================================================================= WHATSAPP / MESSENGER LOG
static int logRowH() { return gPortrait ? 57 : 51; }
static int logRows() { return (SH - CT) / logRowH(); }
static int logCount() {
  if (gScreen == S_CALLLOG) return gCallN > 0 ? gCallN : 0;
  Hist* h[HIST_MAX]; return histFor(gLogApp, h);
}
static void openAppLog(uint8_t app) { gLogApp = app; gListTop = 0; go(S_APPLOG); }

static void logRowFrame(int y, int h) { tft.fillRoundRect(4, y + 2, SW - 8, h - 4, 10, C_CARD); }
static void drawWhenAt(int y, uint32_t when) {
  char t[16]; bool latin; fmtWhen(when, t, &latin);
  if (latin) drawTimeSmall(12, y, t, C_MUTED, C_CARD);
  else ui::text(tft, 8, y - 11, 44, F_SMALL, t, C_MUTED, C_CARD, ALIGN_LEFT, TDIR);
}

static void drawAppLog() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  bool wa = isWa(gLogApp);
  tft.fillRect(0, 0, SW, HEAD_H, C_CARD);
  appIcon(gLogApp, SW - 22, HEAD_H / 2, 12, C_CARD);
  ui::text(tft, 80, 0, SW - 120, F_TITLE, gPortrait ? (wa ? TR("واتساب", "WhatsApp") : TR("ماسنجر", "Messenger")) : (wa ? TR("سجل واتساب", "WhatsApp log") : TR("سجل ماسنجر", "Messenger log")), C_FG, C_CARD, TALIGN, TDIR);
  backButton();
  Hist* hs[HIST_MAX]; int k = histFor(gLogApp, hs);
  int RH = logRowH(), ROWS = logRows();
  if (gListTop > k - ROWS) gListTop = k - ROWS;
  if (gListTop < 0) gListTop = 0;
  for (int r = 0; r < ROWS; r++) {
    int i = gListTop + r, y = CT + r * RH;
    if (i >= k) break;
    Hist& h = *hs[i];
    logRowFrame(y, RH);
    bool call = h.kind != H_MSG;
    if (call) emo(NW_SM22, SW - 24, y + RH / 2, 0x1F4DE, C_CARD);
    else { senderIcon(h.nid, h.app, SW - 26, y + RH / 2, 16, C_CARD); if (h.unread) tft.fillCircle(SW - 12, y + 10, 4, C_GREEN); }
    char b[100];
    ui::ellipsize(F_SMALL, h.who, SW - 110, b, sizeof(b));
    ui::textAuto(tft, 60, y + 4, SW - 104, F_SMALL, b, h.unread || call ? C_FG : C_MUTED, C_CARD);
    ui::ellipsize(F_SMALL, h.what, SW - 60, b, sizeof(b));
    if (call) ui::text(tft, 12, y + RH - 28, SW - 56, F_SMALL, b, C_RED, C_CARD, ALIGN_RIGHT, DIR_RTL);
    else ui::textAuto(tft, 12, y + RH - 28, SW - 56, F_SMALL, b, h.unread ? C_FG : C_MUTED, C_CARD);
    drawWhenAt(y + 16, h.when);
    addBtn(4, y, SW - 8, RH, B_ROW0 + r);
  }
  if (k == 0) ui::textCenter(tft, 10, CT + 60, SW - 20, F_BODY, TR("لا يوجد شيء بعد", "Nothing yet"), C_MUTED, C_BG);
  markMissedRead(gLogApp);
}
static void tapAppLog(int b) {
  if (b == B_BACK) { go(S_MENU); return; }
  Hist* hs[HIST_MAX]; int k = histFor(gLogApp, hs);
  int i = gListTop + b - B_ROW0;
  if (b < B_ROW0 || b >= B_ROW0 + logRows() || i >= k) return;
  Hist& h = *hs[i];
  if (h.kind == H_MSG && h.nid && findN(h.nid)) openDetail(h.nid, true);
  else if (h.kind == H_MSG) toast(TR("الرسالة لم تعد على الهاتف", "The message is no longer on the phone"), C_MUTED);
}

// ======================================================================= CALL LOG (from the phone)
static void openCallLog() {
  gListTop = 0;
  uint8_t z = 0;
  if (ble::sendFrame(proto::W_GET_CALLLOG, &z, 0)) { if (gCallN < 0) gCallN = -1; }
  go(S_CALLLOG);
}
static void callArrow(int cx, int cy, uint8_t type) {
  uint16_t c = (type == proto::CL_MISSED || type == proto::CL_REJECTED) ? C_RED : (type == proto::CL_OUT ? C_BLUE : C_GREEN);
  int d = 8;
  if (type != proto::CL_OUT) {    // arrow pointing in (down-left)
    tft.drawWideLine(cx + d, cy - d, cx - d, cy + d, 3, c); tft.drawWideLine(cx - d, cy + d, cx - d, cy, 3, c); tft.drawWideLine(cx - d, cy + d, cx, cy + d, 3, c);
  } else {
    tft.drawWideLine(cx - d, cy + d, cx + d, cy - d, 3, c); tft.drawWideLine(cx + d, cy - d, cx + d, cy, 3, c); tft.drawWideLine(cx + d, cy - d, cx, cy - d, 3, c);
  }
}
enum : uint8_t { CLG_CALL0 = 100 /* .. 111 */ };
static void dialButtonIcon(int cx, int cy, int r, uint16_t c) {     // green circle with a handset
  tft.fillCircle(cx, cy, r, c);
  emo(NW_SM22, cx, cy, 0x1F4DE, c);
}
static void drawCallLog() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("المكالمات", "Calls"), C_GREEN);
  backButton();
  { int bw = gPortrait ? 64 : 96; button(gEn ? SW - 5 - bw : 76, 0, bw, HEAD_H, gPortrait ? TR("الأرقام", "Keypad") : TR("لوحة الأرقام", "Keypad"), C_GREEN, C_BG, B_DIALPAD); }
  if (gCallN < 0) {
    ui::textCenter(tft, 10, CT + 60, SW - 20, gEn ? F_SMALL : F_BODY, ble::connected() ? TR("جارٍ التحميل من الهاتف...", "Loading from the phone...") : TR("الهاتف غير متصل", "Phone not connected"), C_MUTED, C_BG);
    return;
  }
  if (gCallN == 0) {
    ui::textCenter(tft, 10, CT + 50, SW - 20, F_BODY, TR("لا توجد مكالمات", "No calls"), C_MUTED, C_BG);
    ui::textCenter(tft, 10, CT + 90, SW - 20, F_SMALL, TR("امنح التطبيق صلاحية المكالمات", "Allow call access in the app"), C_MUTED, C_BG);
    return;
  }
  int RH = logRowH(), ROWS = logRows();
  if (gListTop > gCallN - ROWS) gListTop = gCallN - ROWS;
  if (gListTop < 0) gListTop = 0;
  for (int r = 0; r < ROWS; r++) {
    int i = gListTop + r, y = CT + r * RH;
    if (i >= gCallN) break;
    CallRec& c = gCalls[i];
    logRowFrame(y, RH);
    callArrow(SW - 24, y + RH / 2, c.type);
    bool missed = c.type == proto::CL_MISSED || c.type == proto::CL_REJECTED;
    const char* who = c.name[0] ? c.name : c.num;
    int x0 = 66;                                     // left of the name: call button + time
    char b[64]; ui::ellipsize(F_SMALL, who, SW - 44 - x0, b, sizeof(b));
    if (!c.name[0]) drawLatin(SW - 44, y + 15, b, missed ? C_RED : C_FG, C_CARD, middle_right);
    else ui::textAuto(tft, x0, y + 4, SW - 48 - x0, F_SMALL, b, missed ? C_RED : C_FG, C_CARD);
    char l2[48];
    if (!c.name[0]) { ui::text(tft, x0, y + RH - 28, SW - 48 - x0, F_SMALL, missed ? TR("مكالمة فائتة", "Missed call") : TR("رقم غير محفوظ", "Unknown number"), C_MUTED, C_CARD, TALIGN, TDIR); }
    else {
      if (c.secs && !gPortrait) snprintf(l2, sizeof(l2), "%d:%02d | %s", c.secs / 60, c.secs % 60, c.num);
      else strlcpy(l2, c.num, sizeof(l2));
      drawLatin(SW - 44, y + RH - 15, l2, C_MUTED, C_CARD, middle_right);
    }
    drawWhenAt(y + RH - 15, c.when);
    addBtn(4, y, SW - 8, RH, B_ROW0 + r);
    if (c.num[0]) { dialButtonIcon(30, y + 17, 14, C_GREEN); addBtn(4, y, 56, RH, CLG_CALL0 + r); }
  }
  markMissedRead(proto::APP_PHONE);
}
static void dialNumber(const char* num, const char* name);
static void tapCallLog(int b) {
  if (b == B_BACK) { go(S_MENU); return; }
  if (b == B_DIALPAD) { go(S_DIAL); return; }
  int r = -1;
  if (b >= CLG_CALL0 && b < CLG_CALL0 + 12) r = b - CLG_CALL0;
  if (r < 0) return;
  int i = gListTop + r;
  if (i < gCallN && gCalls[i].num[0]) dialNumber(gCalls[i].num, gCalls[i].name);
}

// ======================================================================= DIAL PAD
enum : uint8_t { DIAL_K0 = 200 /* .. 211 */, DIAL_PLUS = 212, DIAL_DEL = 213, DIAL_CALL = 214 };
static char gDial[24] = "";
static const char* const DIAL_KEYS[12] = { "1", "2", "3", "4", "5", "6", "7", "8", "9", "*", "0", "#" };
static void drawDialNumber() {
  int y = 36, h = gPortrait ? 50 : 42;
  tft.fillRect(0, y, SW, h, C_BG);
  if (!gDial[0]) { ui::textCenter(tft, 8, y + (h - 24) / 2, SW - 16, F_SMALL, TR("اكتب الرقم", "Type a number"), C_MUTED, C_BG); return; }
  const lgfx::IFont* f = &fonts::Font4;
  tft.setFont(f); if (tft.textWidth(gDial) > SW - 16) f = &fonts::Font2;
  drawLatin(SW / 2, y + h / 2, gDial, C_FG, C_BG, middle_center, f);
}
static void dialKey(int x, int y, int w, int h, const char* label, uint8_t id) {
  tft.fillRoundRect(x + 2, y + 2, w - 4, h - 4, 10, C_KEY);
  drawLatin(x + w / 2, y + h / 2, label, C_FG, C_KEY, middle_center, &fonts::Font4);
  addBtn(x, y, w, h, id);
}
static void drawDial() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("لوحة الاتصال", "Dial pad"), C_GREEN);
  backButton();
  drawDialNumber();
  if (gPortrait) {
    int y0 = 90, kh = 46, kw = SW / 3;
    for (int i = 0; i < 12; i++) dialKey((i % 3) * kw, y0 + (i / 3) * kh, kw, kh, DIAL_KEYS[i], DIAL_K0 + i);
    int y = y0 + 4 * kh + 2;
    dialKey(0, y, kw, 42, "+", DIAL_PLUS);
    tft.fillRoundRect(kw + 6, y + 2, kw - 12, 38, 19, C_GREEN); emo(NW_SM22, kw + kw / 2, y + 21, 0x1F4DE, C_GREEN); addBtn(kw, y, kw, 42, DIAL_CALL);
    button(2 * kw, y, kw, 42, TR("مسح", "Del"), C_CARD2, C_FG, DIAL_DEL);
  } else {
    int y0 = 80, kh = 39, kw = 70;
    for (int i = 0; i < 12; i++) dialKey(4 + (i % 3) * kw, y0 + (i / 3) * kh, kw, kh, DIAL_KEYS[i], DIAL_K0 + i);
    int x = 4 + 3 * kw + 6, w = SW - x - 4;
    dialKey(x, y0, w, kh, "+", DIAL_PLUS);
    button(x, y0 + kh, w, kh, TR("مسح", "Del"), C_CARD2, C_FG, DIAL_DEL);
    tft.fillRoundRect(x + 2, y0 + 2 * kh + 4, w - 4, 2 * kh - 8, 14, C_GREEN);
    emo(NW_SM22, x + w / 2, y0 + 3 * kh - 12, 0x1F4DE, C_GREEN);
    ui::textCenter(tft, x + 4, y0 + 3 * kh + 6, w - 8, F_SMALL, TR("اتصال", "Call"), C_BG, C_GREEN);
    addBtn(x, y0 + 2 * kh, w, 2 * kh, DIAL_CALL);
  }
}
static void dialAppend(const char* k) { size_t n = strlen(gDial); if (n + 1 < sizeof(gDial)) { gDial[n] = k[0]; gDial[n + 1] = 0; } }
static void tapDial(int b) {
  if (b == B_BACK) { openCallLog(); return; }
  if (b >= DIAL_K0 && b < DIAL_K0 + 12) { dialAppend(DIAL_KEYS[b - DIAL_K0]); drawDialNumber(); }
  else if (b == DIAL_PLUS) { if (!gDial[0]) { dialAppend("+"); drawDialNumber(); } }
  else if (b == DIAL_DEL) { size_t n = strlen(gDial); if (n) gDial[n - 1] = 0; drawDialNumber(); }
  else if (b == DIAL_CALL && gDial[0]) dialNumber(gDial, "");
}

// ======================================================================= LED colours
enum : uint8_t { LED_ON = 180, LED_ROW0 = 181 /* .. 184 */, LED_PAL0 = 185 /* .. 191 */, LED_TEST = 192 };
static uint8_t gLedSel = 0;
static const char* const LED_LABELS_AR[4] = { "واتساب", "ماسنجر", "مكالمة فائتة", "تطبيقات أخرى" };
static const char* const LED_LABELS_EN[4] = { "WhatsApp", "Messenger", "Missed call", "Other apps" };
#define LED_LABELS (gEn ? LED_LABELS_EN : LED_LABELS_AR)
static uint16_t ledSwatch(int i) {
  switch (i) {
    case 0: return C_WHITE;
    case 1: return rgb(255, 0, 255);
    case 2: return rgb(0, 255, 255);
    case 3: return rgb(255, 230, 0);
    case 4: return rgb(60, 120, 255);
    case 5: return rgb(40, 220, 100);
  }
  return rgb(255, 60, 60);
}
static void ledRowIcon(int i, int cx, int cy) {
  if (i == 0) waIcon(cx, cy, 10);
  else if (i == 1) msnIcon(cx, cy, 10);
  else emo(NW_SM22, cx, cy, i == 2 ? 0x1F4DE : 0x1F514, C_CARD);
}
static void drawLed() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("اللمبة", "LED"), C_YELLOW);
  backButton();
  int y = 38;
  tft.fillRoundRect(4, y, SW - 8, 34, 8, C_CARD);
  ui::text(tft, 60, y + 5, SW - 70, F_SMALL, gPortrait ? TR("إضاءة للإشعارات الجديدة", "Light for new messages") : TR("إضاءة اللمبة للإشعارات غير المقروءة", "Light for unread messages"), C_FG, C_CARD, TALIGN, TDIR);
  toggleSwitch(8, y + 6, gSet.ledOn);
  addBtn(4, y, SW - 8, 34, LED_ON);
  y += 38;
  for (int i = 0; i < 4; i++) {
    int x, yy, w, h = 36;
    if (gPortrait) { x = 4; w = SW - 8; yy = y + i * 40; }
    else { w = SW / 2 - 6; x = (i % 2) ? 4 : SW / 2 + 2; yy = y + (i / 2) * 40; }
    tft.fillRoundRect(x, yy, w, h, 8, C_CARD);
    if (gLedSel == i) { tft.drawRoundRect(x, yy, w, h, 8, C_YELLOW); tft.drawRoundRect(x + 1, yy + 1, w - 2, h - 2, 7, C_YELLOW); }
    ledRowIcon(i, x + w - 18, yy + 18);
    ui::text(tft, x + 34, yy + 7, w - 64, F_SMALL, LED_LABELS[i], C_FG, C_CARD, gEn ? ALIGN_LEFT : ALIGN_RIGHT, gEn ? DIR_LTR : DIR_RTL);
    tft.fillCircle(x + 18, yy + 18, 10, ledSwatch(gSet.ledCol[i])); tft.drawCircle(x + 18, yy + 18, 11, C_MUTED);
    addBtn(x, yy, w, h, LED_ROW0 + i);
  }
  y += gPortrait ? 162 : 84;
  char lbl[48]; snprintf(lbl, sizeof(lbl), TR("لون %s:", "%s colour:"), LED_LABELS[gLedSel]);
  ui::text(tft, 90, y, SW - 98, F_SMALL, lbl, C_MUTED, C_BG, ALIGN_RIGHT, TDIR);
  button(4, y - 2, 80, 30, TR("تجربة", "Test"), C_CARD2, C_FG, LED_TEST);
  int step = (SW - 16) / 7;
  for (int i = 0; i < 7; i++) {
    int cx = SW - 8 - step / 2 - i * step, cy = y + 44;
    tft.fillCircle(cx, cy, 12, ledSwatch(i));
    if (gSet.ledCol[gLedSel] == i) { tft.drawCircle(cx, cy, 15, C_FG); tft.drawCircle(cx, cy, 16, C_FG); }
    addBtn(cx - step / 2, cy - 18, step, 36, LED_PAL0 + i);
  }
}
static void tapLed(int b) {
  if (b == B_BACK) { led(false, false, false); go(S_MENU); return; }
  if (b == LED_ON) { gSet.ledOn = !gSet.ledOn; saveSettings(); drawLed(); return; }
  if (b >= LED_ROW0 && b < LED_ROW0 + 4) { gLedSel = b - LED_ROW0; drawLed(); return; }
  if (b >= LED_PAL0 && b < LED_PAL0 + 7) { gSet.ledCol[gLedSel] = b - LED_PAL0; saveSettings(); drawLed(); }
  if (b == LED_TEST || (b >= LED_PAL0 && b < LED_PAL0 + 7)) { ledColor(gSet.ledCol[gLedSel]); gLedUntil = millis() + 1500; }
}

// ======================================================================= ABOUT
static void buildDate(char* out) {   // __DATE__ = "Dec 11 2026" -> "2026-12-11"
  static const char* const M = "JanFebMarAprMayJunJulAugSepOctNovDec";
  const char* d = __DATE__;
  char mon[4] = { d[0], d[1], d[2], 0 };
  int m = (strstr(M, mon) - M) / 3 + 1;
  sprintf(out, "%s-%02d-%02d", d + 7, m, atoi(d + 4));
}
static const char* const WA_NUMBER_SHOWN = "+20 106 213 7832";
static const char* const WA_LINK = "https://wa.me/201062137832";

static void drawAbout() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  uint16_t LBG = rgb(11, 10, 16);
  char date[16]; buildDate(date);
  const char* keys[3] = { TR("إصدار البرنامج", "Firmware"), TR("تاريخ الإصدار", "Released"), TR("تطبيق الهاتف", "Phone app") };
  char v1[16]; snprintf(v1, sizeof(v1), "v%s", FW_VERSION);
  char v3[20]; if (gPhoneVer[0]) snprintf(v3, sizeof(v3), "v%s", gPhoneVer); else strcpy(v3, "-");
  const char* vals[3] = { v1, date, v3 };
  if (!gPortrait) {
    tft.fillRect(0, 0, SW, 92, LBG);
    tft.drawJpg(LOGO200_JPG, sizeof(LOGO200_JPG), (SW - LOGO200_W) / 2 + 22, 6);
    tft.drawFastHLine(0, 92, SW, C_LIME);
    tft.fillRoundRect(6, 100, 92, 92, 8, C_WHITE);
    tft.qrcode(WA_LINK, 10, 104, 84, 3);
    ui::textCenter(tft, 2, 196, 100, F_SMALL, TR("امسح للتواصل", "Scan to chat"), C_MUTED, C_BG);
    ui::textCenter(tft, 2, 216, 100, F_SMALL, TR("عبر واتساب", "on WhatsApp"), C_MUTED, C_BG);
    drawLatin(SW - 8, 110, PRODUCT_NAME, C_LIME, C_BG, middle_right, &fonts::FreeSansBold9pt7b);
    int y = 126;
    for (int i = 0; i < 3; i++, y += 29) {
      tft.fillRoundRect(104, y, SW - 108, 26, 6, C_CARD);
      ui::text(tft, 196, y + 2, SW - 206, F_SMALL, keys[i], C_MUTED, C_CARD, ALIGN_RIGHT, DIR_RTL);
      drawLatin(112, y + 13, vals[i], C_FG, C_CARD, middle_left);
    }
    tft.fillRoundRect(104, y, SW - 108, 26, 6, C_CARD);
    waIcon(SW - 18, y + 13, 10);
    drawLatin(SW - 34, y + 13, WA_NUMBER_SHOWN, C_GREEN, C_CARD, middle_right);
  } else {
    tft.fillRect(0, 0, SW, 104, LBG);
    tft.drawJpg(LOGO170_JPG, sizeof(LOGO170_JPG), (SW - LOGO170_W) / 2, 34);
    tft.drawFastHLine(0, 104, SW, C_LIME);
    drawLatin(SW / 2, 120, PRODUCT_NAME, C_LIME, C_BG, middle_center, &fonts::FreeSansBold12pt7b);
    int y = 138;
    for (int i = 0; i < 3; i++, y += 29) {
      tft.fillRoundRect(4, y, SW - 8, 26, 6, C_CARD);
      ui::text(tft, 110, y + 2, SW - 120, F_SMALL, keys[i], C_MUTED, C_CARD, ALIGN_RIGHT, DIR_RTL);
      drawLatin(12, y + 13, vals[i], C_FG, C_CARD, middle_left);
    }
    tft.fillRoundRect(4, y, SW - 8, 26, 6, C_CARD);
    waIcon(SW - 18, y + 13, 10);
    drawLatin(SW - 34, y + 13, WA_NUMBER_SHOWN, C_GREEN, C_CARD, middle_right);
    y += 32;
    tft.fillRoundRect(6, y - 2, 62, 62, 6, C_WHITE);
    tft.qrcode(WA_LINK, 8, y, 58, 2);
    ui::text(tft, 76, y + 6, SW - 84, F_SMALL, TR("امسح الرمز للتواصل", "Scan to chat with"), C_MUTED, C_BG, TALIGN, TDIR);
    ui::text(tft, 76, y + 30, SW - 84, F_SMALL, TR("معنا عبر واتساب", "us on WhatsApp"), C_MUTED, C_BG, TALIGN, TDIR);
  }
  // back button on top of the logo band
  tft.fillRoundRect(4, 4, 56, 26, 8, C_CARD2);
  ui::textCenter(tft, 6, 5, 52, F_SMALL, TR("رجوع", "Back"), C_FG, C_CARD2);
  addBtn(0, 0, 70, 34, B_BACK);
}

// ======================================================================= WEATHER
static void openWeather() {
  if (!gWx.valid || !timeKnown() || nowEpoch() - gWx.updated > 1800) { uint8_t z = 0; ble::sendFrame(proto::W_GET_WEATHER, &z, 0); }
  go(S_WEATHER);
}
static void drawWeather() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("الطقس", "Weather"), C_YELLOW);
  backButton();
  button(gEn ? SW - 85 : 76, 0, 80, HEAD_H, TR("تحديث", "Refresh"), C_CARD2, C_FG, B_REFRESH);
  if (gPortrait) {
    drawWeatherCard(6, 40, SW - 12, 100, true);
    drawHours(6, 148, SW - 12, 84);
  } else {
    drawWeatherCard(6, 40, SW - 12, 96, true);
    drawHours(6, 142, SW - 12, 68);
  }
  if (gWx.valid && gWx.updated) {
    char hm[12]; fmtHM(gWx.updated, hm);
    char b[48]; snprintf(b, sizeof(b), TR("آخر تحديث %s", "Updated %s"), hm);
    ui::textCenter(tft, 6, SH - 26, SW - 12, F_SMALL, b, C_MUTED, C_BG);
  }
}
static void tapWeather(int b) {
  if (b == B_BACK) { go(S_MENU); return; }
  if (b == B_REFRESH) {
    uint8_t z = 0;
    if (ble::sendFrame(proto::W_GET_WEATHER, &z, 0)) toast(TR("جارٍ التحديث...", "Refreshing..."), C_BLUE); else toast(TR("الهاتف غير متصل", "Phone not connected"), C_RED);
  }
}

// ======================================================================= GAMES MENU
enum : uint8_t { GM0 = 193 /* .. 196 */ };
static void blocksStart();
static void gemsOpen();
static void raceStart();
static void drawGames() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  header(TR("الألعاب", "Games"), C_PURPLE);
  backButton();
  static const uint32_t IC[4] = { 0x1F9F1, 0x1F48E, 0x1F3CE, 0x1F0CF };
  const char* NM[4] = { TR("مكعبات", "Blocks"), TR("جواهر", "Gems"), TR("سباق", "Race"), TR("الذاكرة", "Memory") };
  char best[4][40];
  if (gSet.hiBlocks) snprintf(best[0], 40, gPortrait ? TR("أفضل %u", "Best %u") : TR("أفضل نتيجة %u", "Best score %u"), (unsigned)gSet.hiBlocks); else strcpy(best[0], TR("لم تلعب بعد", "Not played yet"));
  if (gSet.hiGems) snprintf(best[1], 40, gPortrait ? TR("أفضل %u", "Best %u") : TR("أفضل نتيجة %u", "Best score %u"), (unsigned)gSet.hiGems); else strcpy(best[1], TR("لم تلعب بعد", "Not played yet"));
  if (gSet.hiRace >= 1000) snprintf(best[2], 40, TR("أفضل %u.%u كم", "Best %u.%u km"), (unsigned)(gSet.hiRace / 1000), (unsigned)(gSet.hiRace % 1000) / 100);
  else if (gSet.hiRace) snprintf(best[2], 40, TR("أفضل %u م", "Best %u m"), (unsigned)gSet.hiRace); else strcpy(best[2], TR("لم تلعب بعد", "Not played yet"));
  if (gSet.memBest) snprintf(best[3], 40, TR("أفضل %u محاولة", "Best %u tries"), gSet.memBest); else strcpy(best[3], TR("لم تلعب بعد", "Not played yet"));
  int ch = (SH - HEAD_H - 8) / 2;
  for (int i = 0; i < 4; i++) {
    int w = SW / 2 - 6, x = (i % 2) ? 4 : SW / 2 + 2, y = HEAD_H + 6 + (i / 2) * ch, h = ch - 6;
    tft.fillRoundRect(x, y, w, h, 14, C_CARD);
    int top = y + (h - 92) / 2;
    emo(NW_ICONS40, x + w / 2, top + 22, IC[i], C_CARD);
    ui::textCenter(tft, x + 4, top + 42, w - 8, F_BODY, NM[i], C_FG, C_CARD);
    ui::textCenter(tft, x + 4, top + 70, w - 8, F_SMALL, best[i], C_MUTED, C_CARD);
    addBtn(x, y, w, h, GM0 + i);
  }
}
static void tapGames(int b) {
  if (b == B_BACK) { go(S_MENU); return; }
  switch (b - GM0) {
    case 0: blocksStart(); break;
    case 1: gemsOpen(); break;
    case 2: raceStart(); break;
    case 3: if (gMemPairs == 0 && gMemMoves == 0) memNew(); go(S_MEMORY); break;
  }
}

// ======================================================================= menu actions
static void tapMenu(int b) {
  if (b == B_BACK) { go(S_HOME); return; }
  if (b < MENU_B0 || b >= MENU_B0 + 12) return;
  switch (b - MENU_B0) {
    case 0: gLogApp = proto::APP_WHATSAPP; requireUnlock(S_APPLOG); break;
    case 1: gLogApp = proto::APP_MESSENGER; requireUnlock(S_APPLOG); break;
    case 2: openCallLog(); break;
    case 3: gListTop = 0; requireUnlock(S_LIST); break;
    case 4: openWeather(); break;
    case 5: go(S_LED); break;
    case 6: go(S_CALC); break;
    case 7: go(S_GAMES); break;
    case 8: go(S_ABOUT); break;
    case 9: screenOff(); break;
    case 10:
      if (!gSet.lockOn) toast(TR("فعّل القفل من الإعدادات أولاً", "Turn on the lock in Settings first"), C_YELLOW);
      else { gLocked = true; go(S_HOME); toast(TR("تم القفل 🔒", "Locked 🔒"), C_GREEN); }
      break;
    case 11: requireUnlock(S_SETTINGS); break;
  }
}
