// Pocket Watch (NotifyWatch firmware) - WhatsApp / Messenger notifications on the E32R28T, with replies,
// calls, weather, an icon menu and small games. Four screen directions (landscape / portrait / flipped).
#include <Arduino.h>
#include <Preferences.h>
#include <sys/time.h>
#include "config.h"
#include "board.h"
#include "backlight.h"
#include "protocol.h"
#include "ble_link.h"
#include "artext.h"
#include <fonts/WiMPAr_Sans16.h>
#include <fonts/WiMPAr_Sans22.h>
#include <fonts/WiMPAr_Bold22.h>
#include <fonts/WiMPAr_Emoji18.h>
#include <fonts/WiMPAr_Emoji24.h>
#include "icons40.h"
#include "wx60.h"
#include "sm22.h"
#include "logo.h"

using namespace wimp_ar;

namespace ui { uint16_t gLineBuf[LINE_W * LINE_H]; }

static LGFX tft;
static Preferences prefs;

// ======================================================================= colours / layout
static uint16_t rgb(uint8_t r, uint8_t g, uint8_t b) { return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3)); }
static uint16_t C_BG, C_CARD, C_CARD2, C_FG, C_MUTED, C_GREEN, C_BLUE, C_RED, C_YELLOW, C_KEY, C_WA, C_MSN, C_PURPLE, C_LIME, C_WHITE, C_BLACK;

// screen size follows the chosen direction (320x240 landscape, 240x320 portrait)
static int SW = 320, SH = 240;
static bool gPortrait = false;
static const int HEAD_H = 34;
static int CT = 36, CH = 170;               // content area under the header
static int FOOT_Y = 208;
static const int FOOT_H = 32;
static const uint8_t ROTS[4] = { 1, 0, 3, 2 };   // landscape, portrait, landscape flipped, portrait flipped
static void applyLayout() {
  SW = tft.width(); SH = tft.height(); gPortrait = SH > SW;
  FOOT_Y = SH - FOOT_H; CT = 36; CH = FOOT_Y - 2 - CT;
}

// fonts with colour emoji
static const Font F_BODY  = withEmoji(WIMP_AR_SANS22, WIMP_AR_EMOJI24);
static const Font F_SMALL = withEmoji(WIMP_AR_SANS16, WIMP_AR_EMOJI18);
static const Font F_TITLE = withEmoji(WIMP_AR_BOLD22, WIMP_AR_EMOJI24);

// ======================================================================= data
struct Notif {
  bool used, unread;
  uint32_t id, when, seq;
  uint8_t app, flags;
  char appName[APPNAME_CAP];
  char title[TITLE_CAP];
  char text[TEXT_CAP];
};
static Notif gN[MAX_NOTIFS];
static uint32_t gSeq = 1;

// recent events for the WhatsApp / Messenger logs (kept after the notification is gone)
enum : uint8_t { H_MSG = 0, H_MISSED_VOICE = 1, H_MISSED_VIDEO = 2 };
struct Hist { bool used, unread; uint8_t app, kind; uint32_t when, nid, seq; char who[64]; char what[96]; };
static Hist gHist[HIST_MAX];

// phone call log (asked from the phone when the screen opens)
struct CallRec { uint8_t type; uint32_t when; uint16_t secs; char name[40]; char num[24]; };
static CallRec gCalls[CALLLOG_MAX];
static int gCallN = -1;                      // -1 = not received yet

// weather from the phone
struct Weather {
  bool valid; int16_t t10, max10, min10; uint8_t code, hum, isDay; uint16_t wind10; uint32_t updated;
  char city[48]; uint8_t nh; struct { uint8_t hour, code; int16_t t10; } hours[6];
};
static Weather gWx = {};
static char gPhoneVer[16] = "";

static char gQuick[MAX_QUICK][QUICK_CAP];
static int  gQuickN = 0;
static const char* const DEFAULT_QUICK[] = {
  "تمام 👍", "حاضر", "في الطريق 🚗", "شكراً 🌹", "سأتصل بك لاحقاً", "مشغول الآن، سأرد بعد قليل",
};

static uint8_t* gImg = nullptr;       // last picture received: 8 byte header + JPEG
static uint32_t gImgLen = 0, gImgId = 0, gImgFailId = 0, gImgFailAt = 0;
static uint8_t gImgFails = 0;
static uint16_t gImgW = 0, gImgH = 0;
static uint32_t gImgAskedId = 0, gImgAskedAt = 0;
static void forgetImage(uint32_t id) {
  if (gImgId == id) gImgId = 0;
  if (gImgFailId == id) { gImgFailId = 0; gImgFails = 0; }
  if (gImgAskedId == id) gImgAskedId = 0;
}

static uint32_t gEpochBase = 0, gEpochMillis = 0;
static int32_t  gUtcOffset = 0;

// ======================================================================= store
static Notif* findN(uint32_t id) {
  for (auto& n : gN) if (n.used && n.id == id) return &n;
  return nullptr;
}
static Notif* upsertN(uint32_t id) {
  Notif* n = findN(id);
  if (!n) {
    for (auto& m : gN) if (!m.used) { n = &m; break; }
    if (!n) {                                   // full: replace the oldest
      n = &gN[0];
      for (auto& m : gN) if (m.seq < n->seq) n = &m;
    }
    memset(n, 0, sizeof(*n));
  }
  n->used = true; n->id = id; n->seq = gSeq++;
  return n;
}
static void removeN(uint32_t id) { Notif* n = findN(id); if (n) n->used = false; }
static int sortedN(Notif** out) {               // newest first
  int k = 0;
  for (auto& n : gN) if (n.used) out[k++] = &n;
  for (int i = 1; i < k; i++) for (int j = i; j > 0 && out[j]->seq > out[j - 1]->seq; j--) { Notif* t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
  return k;
}
static int unreadCount() { int c = 0; for (auto& n : gN) if (n.used && n.unread) c++; return c; }

static bool isWa(uint8_t app) { return app == proto::APP_WHATSAPP || app == proto::APP_WA_BUSINESS; }
static bool sameApp(uint8_t a, uint8_t b) { return a == b || (isWa(a) && isWa(b)); }

static Hist* histAdd(uint8_t app, uint8_t kind, uint32_t when, uint32_t nid, const char* who, const char* what) {
  Hist* h = nullptr;
  for (auto& x : gHist) if (!x.used) { h = &x; break; }
  if (!h) { h = &gHist[0]; for (auto& x : gHist) if (x.seq < h->seq) h = &x; }
  memset(h, 0, sizeof(*h));
  h->used = true; h->unread = true; h->app = app; h->kind = kind; h->when = when; h->nid = nid; h->seq = gSeq++;
  strlcpy(h->who, who, sizeof(h->who));
  strlcpy(h->what, what, sizeof(h->what));
  return h;
}
static int histFor(uint8_t app, Hist** out) {   // newest first
  int k = 0;
  for (auto& h : gHist) if (h.used && sameApp(h.app, app)) out[k++] = &h;
  for (int i = 1; i < k; i++) for (int j = i; j > 0 && out[j]->seq > out[j - 1]->seq; j--) { Hist* t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
  return k;
}
static int missedUnread(uint8_t app) { int c = 0; for (auto& h : gHist) if (h.used && h.unread && h.kind != H_MSG && sameApp(h.app, app)) c++; return c; }
static int appUnread(uint8_t app) {
  int c = missedUnread(app);
  for (auto& n : gN) if (n.used && n.unread && sameApp(n.app, app)) c++;
  return c;
}
static void markMissedRead(uint8_t app) { for (auto& h : gHist) if (h.used && h.kind != H_MSG && sameApp(h.app, app)) h.unread = false; }
static void markHistRead(uint32_t nid) { for (auto& h : gHist) if (h.used && h.nid == nid) h.unread = false; }

// ======================================================================= time
static bool timeKnown() { return gEpochBase != 0; }
static uint32_t nowEpoch() { return gEpochBase + (millis() - gEpochMillis) / 1000; }
static void localTm(uint32_t epoch, struct tm* t) { time_t x = (time_t)epoch + gUtcOffset; gmtime_r(&x, t); }
static bool gH12 = false;              // 12-hour clock (copy of the setting)
static bool gEn = false;               // English menus (copy of the setting)
#define TR(ar, en) (gEn ? (en) : (ar))
#define TALIGN (gEn ? ALIGN_LEFT : ALIGN_RIGHT)   // menu text: right-aligned RTL in Arabic, left-aligned in English
#define TDIR (gEn ? DIR_LTR : DIR_RTL)
static void fmtHM(uint32_t epoch, char* out) {      // out: at least 12 bytes
  if (!epoch || !timeKnown()) { strcpy(out, ""); return; }
  struct tm t; localTm(epoch, &t);
  if (gH12) sprintf(out, "%d:%02d %s", t.tm_hour % 12 ? t.tm_hour % 12 : 12, t.tm_min, t.tm_hour < 12 ? "AM" : "PM");
  else sprintf(out, "%02d:%02d", t.tm_hour, t.tm_min);
}
static bool isToday(uint32_t epoch) {
  if (!timeKnown()) return true;
  struct tm a, b; localTm(epoch, &a); localTm(nowEpoch(), &b);
  return a.tm_yday == b.tm_yday && a.tm_year == b.tm_year;
}

// ======================================================================= LED / sound
// LED colours: white, magenta, cyan, yellow, blue, green, red (bit 1 = R, 2 = G, 4 = B)
static const uint8_t LED_BITS[7] = { 7, 5, 6, 3, 4, 2, 1 };
enum : uint8_t { LK_WA = 0, LK_MSN = 1, LK_MISSED = 2, LK_OTHER = 3 };
static uint32_t gLedUntil = 0;
static uint8_t gLedLast = 5;            // colour of the latest alert
static void led(bool r, bool g, bool b) {
  digitalWrite(LED_R_PIN, r ? LOW : HIGH); digitalWrite(LED_G_PIN, g ? LOW : HIGH); digitalWrite(LED_B_PIN, b ? LOW : HIGH);
}
static void ledColor(uint8_t idx) { uint8_t m = LED_BITS[idx % 7]; led(m & 1, m & 2, m & 4); }
static uint8_t ledKindFor(uint8_t app) { return isWa(app) ? LK_WA : (app == proto::APP_MESSENGER ? LK_MSN : LK_OTHER); }
static void tone2(int hz, int ms) {
  uint32_t halfUs = 500000UL / hz, end = millis() + ms;
  while ((int32_t)(millis() - end) < 0) { dacWrite(SPEAKER_PIN, 150); delayMicroseconds(halfUs); dacWrite(SPEAKER_PIN, 105); delayMicroseconds(halfUs); }
  dacWrite(SPEAKER_PIN, 128);
}
static void beep() {
#if BEEP_ENABLED
  digitalWrite(AMP_EN_PIN, AMP_EN_ON);
  tone2(1320, 70); delay(40); tone2(1760, 90);
  digitalWrite(AMP_EN_PIN, !AMP_EN_ON);
#endif
}

// ----------------------------------------------------------------------- settings (saved in flash)
struct Settings {
  uint8_t  brightness;
  uint16_t offSec;          // 0 = never
  bool     lockOn;
  char     pin[5];
  uint8_t  rot;             // index into ROTS
  bool     peek;            // new message: medium light, swipe up to read
  bool     ledOn;
  uint8_t  ledCol[4];       // LK_* -> colour index
  uint32_t hiBlocks, hiGems, hiRace;   // best scores (race: metres)
  uint16_t memBest;         // fewest tries in the memory game (0 = none yet)
  bool     h12;             // 12-hour clock with AM / PM
  bool     en;              // menus in English (messages stay as they are)
};
static Settings gSet = { DEFAULT_BRIGHTNESS, DEFAULT_OFF_SEC, false, "", 0, true, true, { 5, 4, 6, 0 }, 0, 0, 0, 0 };
static bool gLocked = false;         // notifications hidden until the PIN is entered
static void saveSettings() {
  prefs.putUChar("bright", gSet.brightness);
  prefs.putUShort("offsec", gSet.offSec);
  prefs.putBool("lock", gSet.lockOn);
  prefs.putString("pin", gSet.pin);
  prefs.putUChar("rot", gSet.rot);
  prefs.putBool("peek", gSet.peek);
  prefs.putBool("ledon", gSet.ledOn);
  prefs.putBytes("ledcol", gSet.ledCol, 4);
  prefs.putBool("h12", gSet.h12);
  prefs.putBool("en", gSet.en);
}
static void saveScores() {
  prefs.putUInt("hiblk", gSet.hiBlocks); prefs.putUInt("higem", gSet.hiGems);
  prefs.putUInt("hirace", gSet.hiRace); prefs.putUShort("membest", gSet.memBest);
}
static void loadSettings() {
  gSet.brightness = prefs.getUChar("bright", DEFAULT_BRIGHTNESS);
  if (gSet.brightness < 20) gSet.brightness = 20;
  gSet.offSec = prefs.getUShort("offsec", DEFAULT_OFF_SEC);
  gSet.lockOn = prefs.getBool("lock", false);
  String p = prefs.getString("pin", "");
  strlcpy(gSet.pin, p.c_str(), sizeof(gSet.pin));
  if (strlen(gSet.pin) != 4) gSet.lockOn = false;
  gSet.rot = prefs.getUChar("rot", 0) & 3;
  gSet.peek = prefs.getBool("peek", true);
  gSet.ledOn = prefs.getBool("ledon", true);
  if (prefs.getBytes("ledcol", gSet.ledCol, 4) != 4) { gSet.ledCol[0] = 5; gSet.ledCol[1] = 4; gSet.ledCol[2] = 6; gSet.ledCol[3] = 0; }
  for (auto& c : gSet.ledCol) c %= 7;
  gSet.hiBlocks = prefs.getUInt("hiblk", 0); gSet.hiGems = prefs.getUInt("higem", 0);
  gSet.hiRace = prefs.getUInt("hirace", 0); gSet.memBest = prefs.getUShort("membest", 0);
  gSet.h12 = prefs.getBool("h12", false); gH12 = gSet.h12;
  gSet.en = prefs.getBool("en", false); gEn = gSet.en;
  gLocked = gSet.lockOn;
}

// ======================================================================= screens
enum Screen { S_HOME, S_PEEK, S_LIST, S_DETAIL, S_QUICK, S_KEYS, S_MENU, S_SETTINGS, S_SETTINGS2, S_PIN, S_CALC,
              S_MEMORY, S_CALL, S_APPLOG, S_CALLLOG, S_LED, S_ABOUT, S_WEATHER, S_GAMES, S_BLOCKS, S_GEMS, S_RACE, S_DIAL, S_CHATS, S_CHAT };
static Screen gScreen = S_HOME;
static uint32_t gCurId = 0;        // notification shown in detail / being answered
static int gListTop = 0;
static int gScroll = 0, gContentH = 0;
static uint32_t gToastUntil = 0;
static bool gWasConnected = false;
static bool gNeedRedraw = false;
static void redraw();
static void go(Screen s);

// ----------------------------------------------------------------------- screen power
enum Power { P_ON, P_DIM, P_OFF };
static Power gPower = P_ON;
static uint32_t gLastActivity = 0;
static bool gPeekDim = false;       // the peek screen was lit from "off": medium light
static uint8_t curBright() {
  if (gScreen == S_PEEK && gPeekDim) return gSet.brightness < PEEK_BRIGHT ? gSet.brightness : PEEK_BRIGHT;
  return gSet.brightness;
}
static void wake() {
  gLastActivity = millis();
  if (gPower == P_ON) return;
  Power was = gPower;
  gPower = P_ON;
  if (was == P_OFF) { gNeedRedraw = true; Serial.println("[power] wake"); }
  bl::set(curBright());
}
static void pauseGames();
static void screenOff();

// ----------------------------------------------------------------------- buttons
struct Btn { int16_t x, y, w, h; uint8_t id; };
static Btn gBtns[48];
static int gBtnN = 0;
static void addBtn(int x, int y, int w, int h, uint8_t id) { if (gBtnN < 48) gBtns[gBtnN++] = {(int16_t)x, (int16_t)y, (int16_t)w, (int16_t)h, id}; }
static int hitBtn(int x, int y) {
  for (int i = gBtnN - 1; i >= 0; i--) { const Btn& b = gBtns[i]; if (x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return b.id; }
  return -1;
}
// button ids (one byte): keep the ranges apart
enum : uint8_t { B_BACK = 1, B_UP, B_DOWN, B_DEL, B_REPLY, B_WRITE, B_CLEAR, B_OPEN_LIST, B_OPEN_MENU, B_MORE, B_REFRESH, B_DIALPAD,
                 B_ROW0 = 40, B_QUICK0 = 60 };

static uint16_t appColor(uint8_t app) { return app == proto::APP_MESSENGER ? C_MSN : (isWa(app) ? C_WA : C_MUTED); }
static const char* appLabel(const Notif& n) {
  switch (n.app) {
    case proto::APP_WHATSAPP: return TR("واتساب", "WhatsApp");
    case proto::APP_WA_BUSINESS: return TR("واتساب أعمال", "WA Business");
    case proto::APP_MESSENGER: return TR("ماسنجر", "Messenger");
  }
  return n.appName;
}

// ----------------------------------------------------------------------- drawing helpers
static uint16_t mix565(uint16_t a, uint16_t b, int al /* 0..15 = amount of a */) {
  int r = (((a >> 11) & 31) * al + ((b >> 11) & 31) * (15 - al)) / 15;
  int g = (((a >> 5) & 63) * al + ((b >> 5) & 63) * (15 - al)) / 15;
  int bl = ((a & 31) * al + (b & 31) * (15 - al)) / 15;
  return (uint16_t)((r << 11) | (g << 5) | bl);
}
// a colour emoji from one of the sets, centred on (cx, cy)
static void emo(const wimp_ar::EmojiSet& E, int cx, int cy, uint32_t cp, uint16_t bg) {
  uint16_t key = wimp_ar::emojiKey(cp);
  const wimp_ar::Glyph* e = nullptr;
  for (int i = 0; i < E.n; i++) if (E.g[i].cp == key) { e = &E.g[i]; break; }
  if (!e) return;
  int w = e->w, h = e->h;
  if (w * h > ui::LINE_W * ui::LINE_H) return;
  uint16_t* buf = ui::gLineBuf;
  for (int r = 0; r < h; r++)
    for (int c = 0; c < w; c++) {
      uint32_t idx = e->off + (uint32_t)r * w + c;
      uint8_t byte = E.alpha[idx >> 1];
      uint8_t a = (idx & 1) ? (byte & 0x0F) : (byte >> 4);
      buf[r * w + c] = a == 0 ? bg : (a == 15 ? E.color[idx] : mix565(E.color[idx], bg, a));
    }
  tft.pushImage(cx - w / 2, cy - h / 2, w, h, reinterpret_cast<const lgfx::rgb565_t*>(buf));
}
// simple app badges (drawn, not the real logos)
static void waIcon(int cx, int cy, int r) {
  tft.fillCircle(cx, cy, r, C_WA);
  int ro = r * 66 / 100, ri = ro - (r / 7 > 2 ? r / 7 : 2);
  tft.fillCircle(cx, cy, ro, C_WHITE); tft.fillCircle(cx, cy, ri, C_WA);
  tft.fillTriangle(cx - ro * 80 / 100, cy + ro * 45 / 100, cx - ro * 40 / 100, cy + ro * 85 / 100, cx - ro - r / 6, cy + ro + r / 6, C_WHITE);
  int s = ri * 55 / 100, th = r / 9 > 1 ? r / 9 : 1, dot = r / 7 > 1 ? r / 7 : 1;
  tft.fillArc(cx, cy, s - th, s, 100, 215, C_WHITE);
  tft.fillCircle(cx + (int)(s * cosf(100 * M_PI / 180)), cy + (int)(s * sinf(100 * M_PI / 180)), dot, C_WHITE);
  tft.fillCircle(cx + (int)(s * cosf(215 * M_PI / 180)), cy + (int)(s * sinf(215 * M_PI / 180)), dot, C_WHITE);
}
static void msnIcon(int cx, int cy, int r) {
  tft.fillCircle(cx, cy, r, C_MSN);
  tft.fillCircle(cx, cy, r * 70 / 100, C_PURPLE);
  tft.fillCircle(cx - r / 8, cy - r / 8, r * 62 / 100, C_MSN);
  tft.fillCircle(cx, cy - r / 12, r * 64 / 100, C_WHITE);
  tft.fillTriangle(cx - r * 45 / 100, cy + r * 30 / 100, cx - r * 15 / 100, cy + r * 50 / 100, cx - r * 52 / 100, cy + r * 72 / 100, C_WHITE);
  float k = r / 20.0f; int lw = (int)(2.6f * k); if (lw < 1) lw = 1;
  const int X[4] = { -9, -3, 3, 9 }, Y[4] = { 4, -3, 2, -5 };
  for (int i = 0; i < 3; i++) tft.drawWideLine(cx + X[i] * k, cy - r / 12 + Y[i] * k, cx + X[i + 1] * k, cy - r / 12 + Y[i + 1] * k, lw, C_MSN);
}
static void appIcon(uint8_t app, int cx, int cy, int r, uint16_t bg) {
  if (isWa(app)) waIcon(cx, cy, r);
  else if (app == proto::APP_MESSENGER) msnIcon(cx, cy, r);
  else if (app == proto::APP_PHONE) emo(NW_SM22, cx, cy, 0x1F4DE, bg);
  else { tft.fillCircle(cx, cy, r, C_CARD2); emo(NW_SM22, cx, cy, 0x1F514, C_CARD2); }
}

// ----------------------------------------------------------------------- sender pictures (from the phone's notification)
struct Avatar { uint32_t id, seq; uint16_t len; uint8_t data[AVATAR_CAP]; };
static Avatar* gAv = nullptr;              // AVATAR_N entries, allocated at start
static void avatarStore(uint32_t id, const uint8_t* jpg, uint32_t len) {
  if (!gAv || len == 0 || len > AVATAR_CAP) return;
  Avatar* a = nullptr;
  for (int i = 0; i < AVATAR_N; i++) if (gAv[i].len && gAv[i].id == id) { a = &gAv[i]; break; }
  if (!a) { a = &gAv[0]; for (int i = 0; i < AVATAR_N; i++) { if (!gAv[i].len) { a = &gAv[i]; break; } if (gAv[i].seq < a->seq) a = &gAv[i]; } }
  a->id = id; a->seq = gSeq++; a->len = len; memcpy(a->data, jpg, len);
}
static const Avatar* avatarFor(uint32_t id) {
  if (!gAv || !id) return nullptr;
  for (int i = 0; i < AVATAR_N; i++) if (gAv[i].len && gAv[i].id == id) return &gAv[i];
  return nullptr;
}
// the sender's round picture with the app's badge at the corner; without a picture, the app icon alone
static void avatarDraw(const uint8_t* jpg, uint32_t len, uint8_t app, int cx, int cy, int r, uint16_t bg) {
  float sc = (2.0f * r) / 48.0f;
  tft.drawJpg(jpg, len, cx - r, cy - r, 2 * r, 2 * r, 0, 0, sc, sc);
  for (int dy = -r; dy < r; dy++) {               // round mask
    float yy = dy + 0.5f; int hw = (int)sqrtf((float)r * r - yy * yy);
    if (r - hw > 0) { tft.drawFastHLine(cx - r, cy + dy, r - hw, bg); tft.drawFastHLine(cx + hw, cy + dy, r - hw, bg); }
  }
  int br = r * 42 / 100 < 7 ? 7 : r * 42 / 100, bx = cx - r * 70 / 100, by = cy + r * 70 / 100;   // badge on the left
  tft.fillCircle(bx, by, br + 2, bg);
  appIcon(app, bx, by, br, bg);
}
static void senderIcon(uint32_t id, uint8_t app, int cx, int cy, int r, uint16_t bg) {
  const Avatar* a = avatarFor(id);
  if (!a) { appIcon(app, cx, cy, r * 3 / 4 > 10 ? r * 3 / 4 : r, bg); return; }
  avatarDraw(a->data, a->len, app, cx, cy, r, bg);
}

static void button(int x, int y, int w, int h, const char* label, uint16_t bg, uint16_t fg, uint8_t id, const Font& f = F_SMALL) {
  tft.fillRoundRect(x + 2, y + 2, w - 4, h - 4, 6, bg);
  int th = textHeight(f);
  ui::textCenter(tft, x + 6, y + (h - th) / 2, w - 12, f, label, fg, bg);
  addBtn(x, y, w, h, id);
}
static void arrowButton(int x, int y, int w, int h, bool up, uint8_t id) {
  tft.fillRoundRect(x + 2, y + 2, w - 4, h - 4, 6, C_CARD2);
  int cx = x + w / 2, cy = y + h / 2;
  if (up) tft.fillTriangle(cx - 9, cy + 5, cx + 9, cy + 5, cx, cy - 6, C_FG);
  else    tft.fillTriangle(cx - 9, cy - 5, cx + 9, cy - 5, cx, cy + 6, C_FG);
  addBtn(x, y, w, h, id);
}
static void drawLatin(int x, int y, const char* s, uint16_t fg, uint16_t bg, textdatum_t datum, const lgfx::IFont* font = &fonts::Font2) {
  tft.setFont(font); tft.setTextSize(1); tft.setTextColor(fg, bg); tft.setTextDatum(datum);
  tft.drawString(s, x, y);
}
// Latin text, middle-left datum, where "°" is drawn as a small ring (the fonts have no degree sign)
static int drawDeg(int x, int y, const char* s, uint16_t fg, uint16_t bg, const lgfx::IFont* f) {
  tft.setFont(f); tft.setTextSize(1); tft.setTextColor(fg, bg); tft.setTextDatum(middle_left);
  int fh = tft.fontHeight();
  char seg[24]; int n = 0;
  auto flush = [&]() { if (n) { seg[n] = 0; tft.drawString(seg, x, y); x += tft.textWidth(seg); n = 0; } };
  for (const char* p = s; *p; ) {
    if ((uint8_t)p[0] == 0xC2 && (uint8_t)p[1] == 0xB0) {
      flush();
      int r = fh / 9 > 2 ? fh / 9 : 2;
      tft.drawCircle(x + r + 1, y - fh / 2 + r + 2, r, fg);
      if (r > 2) tft.drawCircle(x + r + 1, y - fh / 2 + r + 2, r - 1, fg);
      x += 2 * r + 4; p += 2;
    } else if (n < 22) seg[n++] = *p++;
    else p++;
  }
  flush();
  return x;
}
// a small time label: "16:58", or "4:58" with a tiny "PM" after it (12-hour clock). x is the left edge, y the middle.
static int drawTimeSmall(int x, int y, const char* hm, uint16_t fg, uint16_t bg) {
  char d[12]; strlcpy(d, hm, sizeof(d));
  char* ap = strchr(d, ' ');
  if (ap) *ap++ = 0;
  drawLatin(x, y, d, fg, bg, middle_left);
  int w = tft.textWidth(d);
  if (ap) { drawLatin(x + w + 2, y + 1, ap, fg, bg, middle_left, &fonts::Font0); w += 2 + tft.textWidth(ap); }
  return w;
}
static void header(const char* title, uint16_t accent) {
  tft.fillRect(0, 0, SW, HEAD_H, C_CARD);
  tft.fillRect(SW - 5, 0, 5, HEAD_H, accent);
  char buf[160];
  int w = SW - 90;
  ui::ellipsize(F_TITLE, title, w - 2, buf, sizeof(buf));
  bool rtl = ui::isRtl(buf);
  ui::text(tft, 80, 0, w, F_TITLE, buf, C_FG, C_CARD, rtl || !gEn ? ALIGN_RIGHT : ALIGN_LEFT, rtl ? DIR_RTL : DIR_LTR);
}
static void backButton() { button(2, 0, 72, HEAD_H, TR("رجوع", "Back"), C_CARD2, C_FG, B_BACK); }

static void toast(const char* msg, uint16_t color) {
  int w = SW - 40 < 260 ? SW - 40 : 260, h = 56, x = (SW - w) / 2, y = (SH - h) / 2;
  tft.fillRoundRect(x, y, w, h, 10, C_CARD2);
  tft.drawRoundRect(x, y, w, h, 10, color);
  ui::textCenter(tft, x + 8, y + (h - textHeight(F_BODY)) / 2, w - 16, F_BODY, msg, color, C_CARD2);
  gToastUntil = millis() + 1600;
}

// ----------------------------------------------------------------------- HOME (clock + weather)
static const char* const WEEKDAYS[] = { "الأحد", "الاثنين", "الثلاثاء", "الأربعاء", "الخميس", "الجمعة", "السبت" };
static const char* const MONTHS[] = { "يناير", "فبراير", "مارس", "أبريل", "مايو", "يونيو", "يوليو", "أغسطس", "سبتمبر", "أكتوبر", "نوفمبر", "ديسمبر" };
static const char* const WEEKDAYS_EN[] = { "Sunday", "Monday", "Tuesday", "Wednesday", "Thursday", "Friday", "Saturday" };
static const char* const MONTHS_EN[] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };

static uint32_t wxEmoji(uint8_t code, bool day) {
  if (code == 0) return day ? 0x2600 : 0x1F319;
  if (code <= 2) return 0x26C5;
  if (code == 3) return 0x2601;
  if (code == 45 || code == 48) return 0x1F32B;
  if (code >= 51 && code <= 57) return 0x1F326;
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return 0x1F327;
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return 0x2744;
  if (code >= 95) return 0x26C8;
  return 0x2601;
}
static const char* wxText(uint8_t code) {
  if (code == 0) return TR("صافٍ", "Clear");
  if (code <= 2) return TR("غائم جزئياً", "Few clouds");
  if (code == 3) return TR("غائم", "Cloudy");
  if (code == 45 || code == 48) return TR("ضباب", "Fog");
  if (code >= 51 && code <= 57) return TR("رذاذ", "Drizzle");
  if ((code >= 61 && code <= 67) || (code >= 80 && code <= 82)) return TR("ممطر", "Rain");
  if ((code >= 71 && code <= 77) || code == 85 || code == 86) return TR("ثلج", "Snow");
  if (code >= 95) return TR("عاصفة رعدية", "Thunderstorm");
  return "";
}
static void fmtT(int16_t t10, char* out) { int v = t10 >= 0 ? (t10 + 5) / 10 : (t10 - 5) / 10; sprintf(out, "%d°", v); }

static int clockY() { return gPortrait ? 78 : 70; }
static void drawClock() {
  char hm[12] = "--:--";
  if (timeKnown()) fmtHM(nowEpoch(), hm);
  int cy = clockY();
  tft.fillRect(0, 34, SW, 108, C_BG);
  const lgfx::IFont* big = gPortrait ? &fonts::DejaVu56 : &fonts::DejaVu72;
  char* ap = strchr(hm, ' ');
  if (ap) {                                   // 12-hour: "5:07" big, "PM" small beside it
    *ap++ = 0;
    tft.setFont(big); int w1 = tft.textWidth(hm), fh = tft.fontHeight();
    tft.setFont(&fonts::DejaVu24); int w2 = tft.textWidth(ap);
    int x0 = (SW - w1 - 8 - w2) / 2;
    drawLatin(x0, cy, hm, C_FG, C_BG, middle_left, big);
    drawLatin(x0 + w1 + 8, cy - fh / 2 + 18, ap, C_YELLOW, C_BG, middle_left, &fonts::DejaVu24);
  } else drawLatin(SW / 2, cy, hm, C_FG, C_BG, middle_center, big);
  char d[64] = "";
  if (timeKnown()) {
    struct tm t; localTm(nowEpoch(), &t);
    if (gEn) snprintf(d, sizeof(d), gPortrait ? "%.3s, %d %s" : "%s, %d %s", WEEKDAYS_EN[t.tm_wday], t.tm_mday, MONTHS_EN[t.tm_mon]);
    else snprintf(d, sizeof(d), "%s %d %s", WEEKDAYS[t.tm_wday], t.tm_mday, MONTHS[t.tm_mon]);
  } else strcpy(d, TR("اربط الهاتف لضبط الوقت", "Connect the phone to set the time"));
  ui::textCenter(tft, 6, 108, SW - 12, F_BODY, d, C_MUTED, C_BG);
}

// ----------------------------------------------------------------------- battery (IO34, LiPo through the board's charger)
struct Battery { bool present, charging, full; uint8_t pct; uint16_t mv; int16_t minsToFull; };
static Battery gBat = { false, false, false, 0, 0, -1 };
static void batteryPoll(bool force);
// battery symbol: w x h body plus a small tip on the left (RTL screens read it the same way phones draw it)
static void drawBattery(int x, int y, const Battery& b, uint16_t bg) {
  const int w = 26, h = 13;
  uint16_t col = b.charging ? C_GREEN : (b.pct <= 15 ? C_RED : (b.pct <= 30 ? C_YELLOW : C_FG));
  tft.fillRect(x - 3, y - 1, w + 6, h + 2, bg);
  tft.drawRoundRect(x + 3, y, w - 3, h, 3, C_MUTED);
  tft.fillRect(x, y + 4, 3, h - 8, C_MUTED);
  int fw = (w - 7) * b.pct / 100; if (b.pct && fw < 2) fw = 2;
  if (fw) tft.fillRect(x + w - 2 - fw, y + 2, fw, h - 4, col);
  if (b.charging) {                              // lightning bolt
    int cx = x + 3 + (w - 3) / 2, cy = y + h / 2;
    tft.fillTriangle(cx + 2, cy - 6, cx - 4, cy + 1, cx + 1, cy + 1, C_WHITE);
    tft.fillTriangle(cx - 2, cy + 6, cx + 4, cy - 1, cx - 1, cy - 1, C_WHITE);
  }
}
// "64%" or, while charging in landscape, "64% - 1:10" (time left to full)
static int drawBatteryGroup(int right, int cy, uint16_t bg) {   // returns the left edge used
  if (!gBat.present) return right;
  drawBattery(right - 26, cy - 6, gBat, bg);
  char b[24];
  if (gBat.charging && gBat.full) snprintf(b, sizeof(b), "100%%");
  else if (gBat.charging && gBat.minsToFull > 0 && !gPortrait) snprintf(b, sizeof(b), "%d:%02d  %d%%", gBat.minsToFull / 60, gBat.minsToFull % 60, gBat.pct);
  else snprintf(b, sizeof(b), "%d%%", gBat.pct);
  uint16_t col = gBat.charging ? C_GREEN : (gBat.pct <= 15 ? C_RED : C_MUTED);
  drawLatin(right - 32, cy, b, col, bg, middle_right);
  tft.setFont(&fonts::Font2);
  return right - 32 - tft.textWidth(b);
}

static bool callBannerActive();
static void drawCallBanner();
static void drawHomeStatus() {
  tft.fillRect(0, 0, SW, 34, C_BG);
  bool c = ble::connected();
  tft.fillCircle(SW - 12, 17, 5, c ? C_GREEN : C_RED);
  int right = SW - 24;
  if (!gPortrait) {
    const char* ct = c ? TR("متصل", "Connected") : TR("غير متصل", "Offline");
    int tw = textWidth(F_SMALL, ct);
    ui::text(tft, right - tw, 6, tw, F_SMALL, ct, c ? C_GREEN : C_RED, C_BG, ALIGN_RIGHT, DIR_RTL);
    right -= tw + 12;
  }
  drawBatteryGroup(right, 17, C_BG);
  // a small handle: pull down from the top to open the menu
  tft.fillRoundRect(SW / 2 - 26, 1, 52, 6, 3, C_YELLOW);
  // unread per app: [WA n] [MSN n] [missed calls n]
  int x = 6; char b[8];
  if (callBannerActive()) { drawCallBanner(); x += 38; }   // small green handset during a call: touch it to go back
  int wa = appUnread(proto::APP_WHATSAPP), ms = appUnread(proto::APP_MESSENGER), ph = missedUnread(proto::APP_PHONE);
  int other = 0; for (auto& n : gN) if (n.used && n.unread && n.app == proto::APP_OTHER) other++;
  if (wa) { waIcon(x + 11, 17, 11); snprintf(b, sizeof(b), "%d", wa); drawLatin(x + 26, 17, b, C_FG, C_BG, middle_left); x += 46; }
  if (ms) { msnIcon(x + 11, 17, 11); snprintf(b, sizeof(b), "%d", ms); drawLatin(x + 26, 17, b, C_FG, C_BG, middle_left); x += 46; }
  if (ph) { emo(NW_SM22, x + 11, 17, 0x1F4DE, C_BG); snprintf(b, sizeof(b), "%d", ph); drawLatin(x + 25, 17, b, C_RED, C_BG, middle_left); x += 46; }
  if (other) { emo(NW_SM22, x + 11, 17, 0x1F514, C_BG); snprintf(b, sizeof(b), "%d", other); drawLatin(x + 25, 17, b, C_FG, C_BG, middle_left); x += 46; }
}

static void drawWeatherCard(int x, int y, int w, int h, bool big) {
  tft.fillRoundRect(x, y, w, h, 14, C_CARD);
  if (!gWx.valid) {
    ui::textCenter(tft, x + 8, y + h / 2 - 24, w - 16, F_SMALL, TR("الطقس غير متاح بعد", "No weather yet"), C_MUTED, C_CARD);
    ui::textCenter(tft, x + 8, y + h / 2 + 2, w - 16, F_SMALL, TR("فعّل الموقع في تطبيق الهاتف", "Turn on location in the phone app"), C_MUTED, C_CARD);
    return;
  }
  char b[16];
  emo(NW_WX60, x + 44, y + h / 2, wxEmoji(gWx.code, gWx.isDay), C_CARD);
  fmtT(gWx.t10, b); drawDeg(x + 82, y + 30, b, C_FG, C_CARD, &fonts::DejaVu40);
  char mm[24], a[8], c[8]; fmtT(gWx.max10, a); fmtT(gWx.min10, c); snprintf(mm, sizeof(mm), "%s / %s", a, c);
  bool twoRows = big && gPortrait;                 // narrow card: humidity / wind on their own line
  drawDeg(x + 84, y + (twoRows ? 70 : h - 20), mm, C_MUTED, C_CARD, &fonts::Font2);
  int tx = x + (gPortrait ? 146 : 160), tw = x + w - 10 - tx;
  char city[64]; ui::ellipsize(F_TITLE, gWx.city, tw, city, sizeof(city));
  ui::text(tft, tx, y + 8, tw, F_TITLE, city, C_FG, C_CARD, ALIGN_RIGHT, ui::isRtl(city) ? DIR_RTL : DIR_LTR);
  ui::text(tft, tx - 10, y + 36, tw + 10, F_SMALL, wxText(gWx.code), C_YELLOW, C_CARD, ALIGN_RIGHT, DIR_RTL);
  if (big || !gPortrait) {
    snprintf(b, sizeof(b), "%d%%", gWx.hum);
    int ry = y + h - (twoRows ? 12 : 18);
    emo(NW_SM22, x + w - 20, ry, 0x1F4A7, C_CARD); drawLatin(x + w - 34, ry, b, C_MUTED, C_CARD, middle_right);
    snprintf(b, sizeof(b), "%d km/h", (gWx.wind10 + 5) / 10);
    emo(NW_SM22, x + w - 82, ry, 0x1F4A8, C_CARD); drawLatin(x + w - 96, ry, b, C_MUTED, C_CARD, middle_right);
  }
}
static void drawHours(int x, int y, int w, int h) {
  tft.fillRoundRect(x, y, w, h, 14, C_CARD);
  int n = gWx.nh > 4 ? 4 : gWx.nh;
  if (!gWx.valid || n == 0) return;
  int cw = w / n;
  for (int i = 0; i < n; i++) {
    int cx = x + w - cw / 2 - i * cw;                 // right to left: soonest on the right
    char hh[8]; sprintf(hh, "%02d:00", gWx.hours[i].hour);
    drawLatin(cx, y + 10, hh, C_MUTED, C_CARD, middle_center, &fonts::Font0);
    bool day = gWx.hours[i].hour >= 6 && gWx.hours[i].hour < 18;
    emo(NW_SM22, cx, y + h / 2 - 2, wxEmoji(gWx.hours[i].code, day), C_CARD);
    char t[8]; fmtT(gWx.hours[i].t10, t);
    drawDeg(cx - 10, y + h - 12, t, C_FG, C_CARD, &fonts::Font2);
  }
}

static void drawHome() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  drawHomeStatus();
  drawClock();
  addBtn(0, 0, SW, 34, B_OPEN_LIST);
  addBtn(0, 34, SW, 106, B_OPEN_MENU);         // the clock: a double tap switches the screen off
  if (gPortrait) {
    drawWeatherCard(6, 146, SW - 12, 92, false);
    drawHours(6, 246, SW - 12, 68);
  } else drawWeatherCard(6, 146, SW - 12, 88, false);
}

// ----------------------------------------------------------------------- PEEK (new message on a dark screen)
static uint32_t gPeekId = 0;
static uint8_t gPeekKind = 0, gPeekApp = 0;   // kind 0 = message (gPeekId), 1 = missed call
static char gPeekWho[64] = "";
static void drawChevrons(int cx, int y) {
  for (int i = 0; i < 3; i++) {
    int cy = y - i * 9; uint16_t c = mix565(C_FG, C_BLACK, 5 + i * 4);
    tft.drawWideLine(cx - 14, cy + 7, cx, cy, 3, c); tft.drawWideLine(cx, cy, cx + 14, cy + 7, 3, c);
  }
}
static void drawPeek() {
  gBtnN = 0;
  tft.fillScreen(C_BLACK);
  char hm[12] = ""; if (timeKnown()) fmtHM(nowEpoch(), hm);
  int y0 = gPortrait ? 30 : 6;
  drawLatin(SW / 2, y0 + 30, hm, C_MUTED, C_BLACK, middle_center, &fonts::DejaVu40);
  int y = y0 + 68, h = 96;
  tft.fillRoundRect(10, y, SW - 20, h, 14, C_CARD);
  bool locked = gSet.lockOn && gLocked;
  const char* who = gPeekWho; uint8_t app = gPeekApp;
  uint32_t when = timeKnown() ? nowEpoch() : 0;
  if (gPeekKind == 0) { Notif* n = findN(gPeekId); if (n) { who = n->title; app = n->app; when = n->when; } }
  senderIcon(gPeekKind == 0 ? gPeekId : 0, app, SW - 38, y + 28, 20, C_CARD);
  int tx = gPortrait ? 66 : 90;   // (title ends before the picture)
  char b[96]; ui::ellipsize(F_TITLE, locked && gPeekKind == 0 ? TR("رسالة جديدة 🔒", "New message 🔒") : who, SW - 58 - tx, b, sizeof(b));
  ui::text(tft, tx, y + 12, SW - 58 - tx, F_TITLE, b, C_FG, C_CARD, ALIGN_RIGHT, ui::isRtl(b) ? DIR_RTL : DIR_LTR);
  fmtHM(when, hm); drawTimeSmall(22, y + 26, hm, C_MUTED, C_CARD);
  const char* l2 = gPeekKind ? TR("مكالمة فائتة", "Missed call") : TR("رسالة جديدة - اسحب لقراءتها", "New message - swipe to read");
  int more = unreadCount() - 1;
  char m2[80]; if (gPeekKind == 0 && more > 0) snprintf(m2, sizeof(m2), "%s (+%d)", l2, more); else strlcpy(m2, l2, sizeof(m2));
  ui::text(tft, 20, y + 56, SW - 40, F_SMALL, m2, gPeekKind ? C_RED : C_MUTED, C_CARD, ALIGN_RIGHT, DIR_RTL);
  drawChevrons(SW / 2, SH - 40);
  ui::textCenter(tft, 10, SH - 28, SW - 20, F_SMALL, TR("اسحب للأعلى للعرض", "Swipe up to view"), C_FG, C_BLACK);
}
static void showPeek(uint8_t kind, uint32_t id, uint8_t app, const char* who) {
  bool wasOff = gPower != P_ON || (gScreen == S_PEEK && gPeekDim);
  gPeekKind = kind; gPeekId = id; gPeekApp = app; strlcpy(gPeekWho, who, sizeof(gPeekWho));
  gPeekDim = wasOff;
  gScreen = S_PEEK;
  drawPeek();
  if (gPower != P_ON) { gPower = P_ON; Serial.println("[power] peek"); }
  gLastActivity = millis();
  bl::set(curBright());
}

// ----------------------------------------------------------------------- LIST (all notifications)
static int listRowH() { return gPortrait ? 66 : 57; }
static int listRows() { return (FOOT_Y - CT) / listRowH(); }

static void drawList() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  Notif* s[MAX_NOTIFS]; int k = sortedN(s);
  char t[48]; snprintf(t, sizeof(t), TR("الإشعارات (%d)", "Notifications (%d)"), k);
  header(t, C_GREEN);
  backButton();
  int RH = listRowH(), ROWS = listRows();
  if (gListTop > k - 1) gListTop = k > 0 ? k - 1 : 0;
  if (gListTop < 0) gListTop = 0;
  for (int r = 0; r < ROWS; r++) {
    int i = gListTop + r, y = CT + r * RH;
    if (i >= k) break;
    Notif& n = *s[i];
    tft.fillRoundRect(4, y + 1, SW - 8, RH - 3, 8, C_CARD);
    senderIcon(n.id, n.app, SW - 26, y + 21, 17, C_CARD);
    if (n.unread) tft.fillCircle(SW - 26, y + RH - 10, 4, C_GREEN);
    char b[200];
    ui::ellipsize(F_SMALL, n.title, SW - 116, b, sizeof(b));
    ui::textAuto(tft, 60, y + 4, SW - 108, F_SMALL, b, C_FG, C_CARD);
    char hm[12]; fmtHM(n.when, hm);
    drawTimeSmall(12, y + 16, hm, C_MUTED, C_CARD);
    ui::ellipsize(F_SMALL, n.text, SW - 62, b, sizeof(b));
    ui::textAuto(tft, 10, y + (gPortrait ? 34 : 28), SW - 58, F_SMALL, b, n.unread ? C_FG : C_MUTED, C_CARD);
    addBtn(4, y, SW - 8, RH, B_ROW0 + r);
  }
  if (k == 0) ui::textCenter(tft, 10, CT + 60, SW - 20, F_BODY, TR("لا توجد إشعارات", "No notifications"), C_MUTED, C_BG);
  tft.fillRect(0, FOOT_Y, SW, FOOT_H, C_BG);
  int bw = gPortrait ? 64 : 80;
  arrowButton(SW - bw, FOOT_Y, bw, FOOT_H, true, B_UP);
  arrowButton(SW - 2 * bw, FOOT_Y, bw, FOOT_H, false, B_DOWN);
  if (k > 0) button(0, FOOT_Y, SW - 2 * bw - 4 < 110 ? SW - 2 * bw - 4 : 110, FOOT_H, TR("مسح الكل", "Clear all"), C_CARD2, C_RED, B_CLEAR);
}

// ----------------------------------------------------------------------- DETAIL
static const int MAX_LINES = 90;
static ui::WLine gLines[MAX_LINES];
static int gLineN = 0;
static const int LH = 31;                   // line height of the body font
static const int IMG_GAP = 8, IMG_PLACE_H = 50;

static bool detailHasImage(const Notif& n) { return n.flags & (proto::F_HAS_IMAGE | proto::F_VIDEO); }
static int imageBoxH(const Notif& n) {
  if (!detailHasImage(n)) return 0;
  if (gImgId == n.id) return gImgH + 2 * IMG_GAP;
  return IMG_PLACE_H + 2 * IMG_GAP;
}
static void layoutDetail(const Notif& n) {
  gLineN = ui::wrap(F_BODY, n.text, SW - 20, gLines, MAX_LINES);
  gContentH = gLineN * LH + imageBoxH(n);
}
static int maxScroll() { return gContentH > CH ? gContentH - CH : 0; }

static void playBadge(int cx, int cy) {
  tft.fillCircle(cx, cy, 22, rgb(20, 20, 20)); tft.drawCircle(cx, cy, 22, C_WHITE);
  tft.fillTriangle(cx - 7, cy - 12, cx - 7, cy + 12, cx + 13, cy, C_WHITE);
}
static void drawContent() {
  Notif* n = findN(gCurId);
  if (!n) return;
  static char line[TEXT_CAP];
  tft.setClipRect(0, CT, SW, CH);
  int y = CT - gScroll;
  for (int i = 0; i < gLineN; i++, y += LH) {
    if (y + LH <= CT || y >= CT + CH) continue;
    const ui::WLine& L = gLines[i];
    memcpy(line, n->text + L.off, L.len); line[L.len] = 0;
    ui::text(tft, 10, y, SW - 20, F_BODY, line, C_FG, C_BG, L.rtl ? ALIGN_RIGHT : ALIGN_LEFT, L.rtl ? DIR_RTL : DIR_LTR);
  }
  int ih = imageBoxH(*n);
  if (ih && y < CT + CH && y + ih > CT) {
    tft.fillRect(0, y, SW, ih, C_BG);
    bool video = n->flags & proto::F_VIDEO;
    if (gImgId == n->id) {
      int x = (SW - gImgW) / 2;
      tft.drawJpg(gImg + 8, gImgLen, x, y + IMG_GAP);
      if (video) {
        playBadge(SW / 2, y + IMG_GAP + gImgH / 2);
        tft.fillRoundRect(x + 4, y + IMG_GAP + gImgH - 26, 64, 22, 8, rgb(20, 20, 20));
        ui::textCenter(tft, x + 6, y + IMG_GAP + gImgH - 26, 60, F_SMALL, TR("فيديو", "Video"), C_WHITE, rgb(20, 20, 20));
      }
    } else {
      int px = gPortrait ? 12 : 40;
      tft.fillRoundRect(px, y + IMG_GAP, SW - 2 * px, IMG_PLACE_H, 8, C_CARD);
      bool failed = gImgFailId == n->id && gImgFails >= 3;
      const char* msg = failed ? (video ? TR("🎬 فيديو - لا توجد لقطة", "🎬 Video - no preview") : TR("تعذر جلب الصورة من الهاتف", "Could not get the picture"))
                               : (video ? TR("جارٍ تحميل لقطة الفيديو...", "Loading video frame...") : TR("جارٍ تحميل الصورة...", "Loading picture..."));
      ui::textCenter(tft, px + 6, y + IMG_GAP + (IMG_PLACE_H - textHeight(F_SMALL)) / 2, SW - 2 * px - 12, F_SMALL, msg, C_MUTED, C_CARD);
    }
  }
  y += ih;
  if (y < CT + CH) tft.fillRect(0, y < CT ? CT : y, SW, CT + CH - (y < CT ? CT : y), C_BG);
  tft.clearClipRect();
  // scroll bar
  tft.fillRect(0, CT, 4, CH, C_BG);
  if (gContentH > CH) {
    int bh = CH * CH / gContentH; if (bh < 12) bh = 12;
    int by = CT + (CH - bh) * gScroll / maxScroll();
    tft.fillRoundRect(0, by, 4, bh, 2, C_MUTED);
  }
}

static void requestImageIfNeeded(const Notif& n) {
  if (!detailHasImage(n) || gImgId == n.id) return;
  if (gImgFailId == n.id && (gImgFails >= 3 || millis() - gImgFailAt < 3000)) return;   // try 3 times, 3 s apart
  if (gImgAskedId == n.id && millis() - gImgAskedAt < 8000) return;
  uint8_t p[8]; proto::wr32(p, n.id); proto::wr16(p + 4, SW - 8); proto::wr16(p + 6, 200);
  if (ble::sendFrame(proto::W_GET_IMAGE, p, 8)) { gImgAskedId = n.id; gImgAskedAt = millis(); }
}

static void drawDetail() {
  Notif* n = findN(gCurId);
  if (!n) return;
  gBtnN = 0;
  tft.fillScreen(C_BG);
  tft.fillRect(0, 0, SW, HEAD_H, C_CARD);
  senderIcon(n->id, n->app, SW - 22, HEAD_H / 2, 15, C_CARD);
  char buf[160]; ui::ellipsize(F_TITLE, n->title, SW - 104, buf, sizeof(buf));
  ui::text(tft, 56, 0, SW - 100, F_TITLE, buf, C_FG, C_CARD, ALIGN_RIGHT, ui::isRtl(buf) ? DIR_RTL : DIR_LTR);
  char hm[12]; fmtHM(n->when, hm);
  drawTimeSmall(8, HEAD_H / 2, hm, C_MUTED, C_CARD);
  drawContent();
  tft.fillRect(0, FOOT_Y, SW, FOOT_H, C_BG);
  bool canReply = n->flags & proto::F_CAN_REPLY;
  // portrait: narrower arrows so the words fit (Back | up | down | Delete | Reply)
  int wb = gPortrait ? 52 : SW / 5, wa = gPortrait ? 40 : SW / 5, wd = gPortrait ? 46 : SW / 5;
  int x = SW - wb;
  button(x, FOOT_Y, wb, FOOT_H, TR("رجوع", "Back"), C_CARD2, C_FG, B_BACK);
  x -= wa; arrowButton(x, FOOT_Y, wa, FOOT_H, true, B_UP);
  x -= wa; arrowButton(x, FOOT_Y, wa, FOOT_H, false, B_DOWN);
  x -= wd; button(x, FOOT_Y, wd, FOOT_H, gPortrait ? TR("حذف", "Del") : TR("حذف", "Delete"), C_CARD2, C_RED, B_DEL);
  if (canReply) button(0, FOOT_Y, x, FOOT_H, TR("رد", "Reply"), C_GREEN, C_BG, B_REPLY);
  else { tft.fillRoundRect(2, FOOT_Y + 2, x - 4, FOOT_H - 4, 6, C_CARD); ui::textCenter(tft, 6, FOOT_Y + 3, x - 12, F_SMALL, TR("رد", "Reply"), C_MUTED, C_CARD); }
  addBtn(0, CT, SW, CH, 0);   // content area (drag to scroll)
  requestImageIfNeeded(*n);
}

static void openDetail(uint32_t id, bool fresh) {
  Notif* n = findN(id);
  if (!n) return;
  gCurId = id; gScreen = S_DETAIL;
  n->unread = false;
  markHistRead(id);
  if (gImgId == id && gImgW > SW - 4) gImgId = 0;    // picture made for the other screen direction
  layoutDetail(*n);
  // newest messages are at the end: show the end of the text (and the picture, if any)
  gScroll = 0;
  if (fresh) {
    int textEnd = gLineN * LH;
    gScroll = detailHasImage(*n) ? textEnd - LH * 2 : textEnd - CH;
    if (gScroll > maxScroll()) gScroll = maxScroll();
    if (gScroll < 0) gScroll = 0;
  }
  drawDetail();
}

// ----------------------------------------------------------------------- QUICK REPLIES
static void drawQuick() {
  Notif* n = findN(gCurId);
  gBtnN = 0;
  tft.fillScreen(C_BG);
  char t[TITLE_CAP + 16]; snprintf(t, sizeof(t), TR("رد على %s", "Reply to %s"), n ? n->title : "");
  header(t, C_GREEN);
  int cols = 2, bw = SW / cols, bh = 56;
  int rows = (FOOT_Y - CT) / bh;
  int k = gQuickN < rows * cols ? gQuickN : rows * cols;
  for (int i = 0; i < k; i++) {
    int r = i / cols, c = i % cols;
    int x = SW - (c + 1) * bw, y = CT + r * bh;
    tft.fillRoundRect(x + 3, y + 3, bw - 6, bh - 6, 8, C_CARD);
    const Font* fonts[] = { &F_BODY, &F_SMALL };
    const Font* f = pickFont(fonts, 2, gQuick[i], bw - 16, ui::isRtl(gQuick[i]) ? DIR_RTL : DIR_LTR);
    char b[QUICK_CAP + 4]; ui::ellipsize(*f, gQuick[i], bw - 16, b, sizeof(b));
    ui::textCenter(tft, x + 8, y + (bh - textHeight(*f)) / 2, bw - 16, *f, b, C_FG, C_CARD);
    addBtn(x, y, bw, bh, B_QUICK0 + i);
  }
  tft.fillRect(0, FOOT_Y, SW, FOOT_H, C_BG);
  button(SW - 90, FOOT_Y, 90, FOOT_H, TR("رجوع", "Back"), C_CARD2, C_FG, B_BACK);
  button(0, FOOT_Y, SW - 100 < 180 ? SW - 100 : 180, FOOT_H, TR("كتابة رسالة", "Write a message"), C_BLUE, C_BG, B_WRITE);
}

// ----------------------------------------------------------------------- KEYBOARD
enum KbMode { KB_AR, KB_EN, KB_NUM, KB_EMOJI };
static KbMode gKb = KB_AR;
static char gCompose[420];
static int KY0 = 60, KH = 36, KW = 32;
static void kbLayout() { KW = SW / 11; KY0 = gPortrait ? 72 : 60; KH = gPortrait ? 46 : 36; }
// letters as on the standard Android keyboards (Arabic / QWERTY); a 4th row with what those keep on long presses
static const char* const KB_AR_ROWS[4][11] = {
  {"ض", "ص", "ث", "ق", "ف", "غ", "ع", "ه", "خ", "ح", "ج"},
  {"ش", "س", "ي", "ب", "ل", "ا", "ت", "ن", "م", "ك", "ط"},
  {"ذ", "ء", "ؤ", "ر", "ى", "ة", "و", "ز", "ظ", "د"},
  {"ئ", "لا", "أ", "إ", "آ", "،", "؟", ".", "!"},
};
static const uint8_t KB_AR_N[4] = { 11, 11, 10, 9 };
static const char* const KB_EN_ROWS[4][11] = {
  {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p"},
  {"a", "s", "d", "f", "g", "h", "j", "k", "l"},
  {"z", "x", "c", "v", "b", "n", "m", ",", "."},
  {"'", "?", "!", "-", "@", ":", "(", ")", "/", "#"},
};
static const uint8_t KB_EN_N[4] = { 10, 9, 9, 10 };
static const char* const KB_NUM_ROWS[4][11] = {
  {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"},
  {"١", "٢", "٣", "٤", "٥", "٦", "٧", "٨", "٩", "٠"},
  {"+", "-", "*", "/", "=", "%", "&", "(", ")", "!"},
  {"@", "#", ":", ";", "'", "\"", "_", "?", ".", ","},
};
static const char* const KB_EMOJI_ROWS[4][11] = {
  {"😂", "❤️", "😍", "😊", "🙏", "👍", "😭", "😘", "🥰", "😁"},
  {"🤣", "😅", "😉", "😎", "🤔", "😢", "😡", "😴", "🤗", "😮"},
  {"👌", "👏", "🙌", "💪", "🤝", "✌️", "👋", "🌹", "🎉", "🔥"},
  {"💯", "✅", "❌", "⭐", "☕", "🎂", "🌙", "🕌", "📷", "📍"},
};
static int rowLen(int r) { return gKb == KB_AR ? KB_AR_N[r] : (gKb == KB_EN ? KB_EN_N[r] : 10); }
static int keyW() { return gKb == KB_AR ? KW : SW / 10; }     // Arabic has 11 keys in a row, the others 10
static const char* keyAt(int r, int c) {
  if (gKb == KB_AR) return KB_AR_ROWS[r][c];
  if (gKb == KB_EN) return KB_EN_ROWS[r][c];
  if (gKb == KB_EMOJI) return KB_EMOJI_ROWS[r][c];
  return KB_NUM_ROWS[r][c];
}
// rows are centred and laid out left to right, as on the Android keyboard (Arabic too: ض is on the left)
static int rowX0(int r) { int n = rowLen(r), w = keyW(); return (SW - n * w) / 2; }
static int keyX(int r, int c) { return rowX0(r) + c * keyW(); }
static int keyCol(int r, int x) {
  int n = rowLen(r), w = keyW(), x0 = rowX0(r); int c = (x - x0) / w;
  if (x < x0) c = 0; if (c > n - 1) c = n - 1;
  return c;
}
enum : uint8_t { K_SEND = 100, K_BKSP, K_SPACE, K_NUM, K_LANG, K_CANCEL, K_KEY0 = 120 };

static void drawComposeArea() {
  int h = KY0 - 2;
  tft.fillRect(62, 0, SW - 62, h, C_CARD);
  if (!gCompose[0]) { ui::text(tft, 64, 16, SW - 70, F_SMALL, TR("اكتب ردك...", "Type your reply..."), C_MUTED, C_CARD, TALIGN, TDIR); return; }
  static ui::WLine L[40];
  int n = ui::wrap(F_SMALL, gCompose, SW - 74, L, 40);
  int show = h / 26; if (show < 1) show = 1;
  int first = n > show ? n - show : 0;
  char line[200];
  for (int i = first; i < n; i++) {
    int len = L[i].len < 199 ? L[i].len : 199;
    memcpy(line, gCompose + L[i].off, len); line[len] = 0;
    ui::text(tft, 66, 4 + (i - first) * 26, SW - 74, F_SMALL, line, C_FG, C_CARD,
             L[i].rtl ? ALIGN_RIGHT : ALIGN_LEFT, L[i].rtl ? DIR_RTL : DIR_LTR);
  }
}

static void drawKeys() {
  // remove old key buttons, keep the fixed ones
  int keep = 0;
  for (int i = 0; i < gBtnN; i++) if (gBtns[i].id < K_KEY0) gBtns[keep++] = gBtns[i];
  gBtnN = keep;
  tft.fillRect(0, KY0, SW, KH * 4, C_BG);
  int w = keyW();
  for (int r = 0; r < 4; r++)
    for (int c = 0; c < rowLen(r); c++) {
      int x = keyX(r, c), y = KY0 + r * KH;
      tft.fillRoundRect(x + 1, y + 1, w - 2, KH - 2, 5, C_KEY);
      const char* k = keyAt(r, c);
      const Font& f = (gPortrait && gKb == KB_AR) ? F_SMALL : F_BODY;
      ui::text(tft, x + 1, y + (KH - textHeight(f)) / 2, w - 2, f, k, C_FG, C_KEY, ALIGN_CENTER, gKb == KB_AR ? DIR_RTL : DIR_LTR);
    }
  // one invisible button per row, the column is found from x
  for (int r = 0; r < 4; r++) addBtn(0, KY0 + r * KH, SW, KH, K_KEY0 + r);
  int y = KY0 + 4 * KH, h = SH - y;
  tft.fillRect(0, y, SW, h, C_BG);
  // widths in % of the screen: language 15, 123 15, space 27.5, delete 17.5, send the rest
  int wl = SW * 15 / 100, wn = SW * 15 / 100, ws = SW * 275 / 1000, wd = SW * 175 / 1000, wsend = SW - wl - wn - ws - wd;
  int x = SW;
  x -= wl; button(x, y, wl, h, gKb == KB_EN ? "ع" : "EN", C_CARD2, C_FG, K_LANG);
  // 123 -> emoji -> letters
  x -= wn; button(x, y, wn, h, gKb == KB_NUM ? "😀" : (gKb == KB_EMOJI ? "أبج" : "123"), C_CARD2, C_FG, K_NUM, gKb == KB_NUM ? F_BODY : F_SMALL);
  x -= ws; button(x, y, ws, h, TR("مسافة", "Space"), C_KEY, C_FG, K_SPACE);
  x -= wd; button(x, y, wd, h, TR("مسح", "Del"), C_CARD2, C_YELLOW, K_BKSP);
  button(0, y, wsend, h, TR("إرسال", "Send"), C_GREEN, C_BG, K_SEND);
}

static void drawKeyboard() {
  gBtnN = 0;
  kbLayout();
  tft.fillScreen(C_BG);
  button(0, 0, 60, 30, TR("إلغاء", "Cancel"), C_CARD2, C_RED, K_CANCEL);
  drawComposeArea();
  drawKeys();
}

static void composeAppend(const char* s) {
  size_t a = strlen(gCompose), b = strlen(s);
  if (a + b < sizeof(gCompose) - 1) memcpy(gCompose + a, s, b + 1);
}
static void composeBackspace() {
  for (int round = 0; round < 2; round++) {
    int n = (int)strlen(gCompose);
    if (!n) return;
    n--;
    while (n > 0 && ((uint8_t)gCompose[n] & 0xC0) == 0x80) n--;
    bool selector = strcmp(gCompose + n, "\xEF\xB8\x8F") == 0;   // U+FE0F after an emoji such as ❤️
    gCompose[n] = 0;
    if (!selector) return;
  }
}

static bool gDown = false, gMoved = false, gWakeTouch = false, gConsumed = false;
#include "extra_screens.h"
#include "games.h"
#include "chats.h"

// ----------------------------------------------------------------------- redraw
static void redraw() {
  if (gScreen != S_RACE) raceFree();
  switch (gScreen) {
    case S_HOME: drawHome(); break;
    case S_PEEK: drawPeek(); break;
    case S_LIST: drawList(); break;
    case S_DETAIL: if (findN(gCurId)) drawDetail(); else { gScreen = S_HOME; drawHome(); } break;
    case S_QUICK: drawQuick(); break;
    case S_KEYS: drawKeyboard(); break;
    case S_MENU: drawMenu(); break;
    case S_SETTINGS: drawSettings(); break;
    case S_SETTINGS2: drawSettings2(); break;
    case S_PIN: drawPin(); break;
    case S_CALC: drawCalc(); break;
    case S_MEMORY: drawMemory(); break;
    case S_CALL: if (gCallActive) drawCall(); else { gScreen = S_HOME; drawHome(); } break;
    case S_APPLOG: drawAppLog(); break;
    case S_CALLLOG: drawCallLog(); break;
    case S_LED: drawLed(); break;
    case S_ABOUT: drawAbout(); break;
    case S_WEATHER: drawWeather(); break;
    case S_GAMES: drawGames(); break;
    case S_BLOCKS: drawBlocks(); break;
    case S_GEMS: drawGems(); break;
    case S_RACE: drawRace(); break;
    case S_DIAL: drawDial(); break;
    case S_CHATS: drawChats(); break;
    case S_CHAT: drawChat(); break;
  }
  gNeedRedraw = false;
}
static void go(Screen s) {
  Screen was = gScreen;
  gScreen = s;
  if (was == S_PEEK && s != S_PEEK && gPeekDim) { gPeekDim = false; bl::set(curBright()); }
  redraw();
}

static void pauseGames() { blocksPause(); racePause(); }
static void screenOff() {
  pauseGames();
  bl::set(0); gPower = P_OFF;
  Serial.println("[power] off");
  if (gSet.lockOn) gLocked = true;
  gPeekDim = false;
  if (gScreen != S_HOME && gScreen != S_CALL && (gSet.lockOn || gScreen != S_KEYS)) { gScreen = S_HOME; redraw(); }
}

// ======================================================================= sending to the phone
static void sendReply(const char* text) {
  if (!text[0]) return;
  if (!ble::connected()) { toast(TR("الهاتف غير متصل", "Phone not connected"), C_RED); return; }
  static uint8_t p[sizeof(gCompose) + 8];
  size_t n = strlen(text);
  if (n > sizeof(gCompose) - 1) n = sizeof(gCompose) - 1;
  proto::wr32(p, gCurId);
  memcpy(p + 4, text, n);
  if (ble::sendFrame(proto::W_REPLY, p, 4 + n)) {
    gCompose[0] = 0;
    gScreen = findN(gCurId) ? S_DETAIL : S_HOME;
    redraw();
    toast(TR("جارٍ الإرسال...", "Sending..."), C_BLUE);
    gToastUntil = millis() + 6000;    // the phone answers with the result
  } else toast(TR("فشل الإرسال", "Sending failed"), C_RED);
}
static void sendDismiss(uint32_t id) {
  uint8_t p[4]; proto::wr32(p, id);
  ble::sendFrame(proto::W_DISMISS, p, 4);
}

// ======================================================================= frames from the phone
static void lastLine(const char* text, char* out, int cap) {
  const char* p = strrchr(text, '\n');
  strlcpy(out, p ? p + 1 : text, cap);
}
static void copyStr(char* dst, size_t cap, const uint8_t* src, const uint8_t* end) {
  size_t l = strnlen((const char*)src, end - src);
  if (l >= cap) l = cap - 1;
  memcpy(dst, src, l); dst[l] = 0;
}

static void onNotif(const uint8_t* d, uint32_t len) {
  if (len < 10) return;
  uint32_t id = proto::rd32(d);
  uint8_t app = d[4], flags = d[5];
  uint32_t when = proto::rd32(d + 6);
  const char* s[3] = {"", "", ""};
  const char* p = (const char*)d + 10; const char* end = (const char*)d + len;
  for (int i = 0; i < 3 && p < end; i++) { s[i] = p; while (p < end && *p) p++; p++; }
  if (p > end + 1) return;   // malformed
  Notif* old = findN(id);
  bool sameText = old && strncmp(old->text, s[2], TEXT_CAP - 1) == 0;
  Notif* n = upsertN(id);
  n->app = app; n->flags = flags; n->when = when; n->unread = sameText ? n->unread : true;
  strlcpy(n->appName, s[0], APPNAME_CAP);
  strlcpy(n->title, s[1], TITLE_CAP);
  strlcpy(n->text, s[2], TEXT_CAP);
  // a new message, or the picture arriving a moment after its message: forget the old picture so it is asked again
  if (!sameText || (flags & proto::F_IMG_CHANGED)) {
    forgetImage(id);
    if (gScreen == S_DETAIL && gCurId == id) { layoutDetail(*n); drawContent(); }
  }
  if (flags & proto::F_SILENT) sameText = true;   // re-sent after a reconnect: update the list, no alert
  // repaint once after the whole burst (a reconnect re-sends every notification), not once per frame
  if (sameText) { if (gScreen == S_HOME || gScreen == S_LIST) gNeedRedraw = true; return; }

  char ll[96]; lastLine(n->text, ll, sizeof(ll));
  histAdd(app, H_MSG, when, id, n->title, ll);

  // something new: light, sound, screen on
  gLedLast = gSet.ledCol[ledKindFor(app)];
  if (gSet.ledOn) { ledColor(gLedLast); gLedUntil = millis() + 3000; }
  beep();
  bool wasOff = gPower != P_ON;
  bool locked = gSet.lockOn && gLocked;
  if (gScreen == S_CALL) { wake(); return; }
  if (gSet.peek && (wasOff || gScreen == S_HOME || gScreen == S_PEEK)) { showPeek(0, id, app, n->title); return; }
  wake();
  if (gScreen != S_HOME && gScreen != S_LIST && gScreen != S_DETAIL && gScreen != S_PEEK && !wasOff) {   // typing, a game, settings...: do not interrupt
    char b[TITLE_CAP + 20];
    if (locked) strcpy(b, TR("رسالة جديدة 🔒", "New message 🔒")); else snprintf(b, sizeof(b), TR("رسالة من %s", "Message from %s"), n->title);
    pauseGames();
    toast(b, C_GREEN);
    return;
  }
  if (locked) { go(S_HOME); return; }
  openDetail(id, true);
}

static void onMissed(const uint8_t* d, uint32_t len) {
  if (len < 7) return;
  uint8_t app = d[0], kind = d[1];
  uint32_t when = proto::rd32(d + 2);
  char who[64]; copyStr(who, sizeof(who), d + 6, d + len);
  histAdd(app, kind == proto::MC_VIDEO ? H_MISSED_VIDEO : H_MISSED_VOICE, when, 0, who,
          kind == proto::MC_VIDEO ? TR("مكالمة فيديو فائتة", "Missed video call") : (app == proto::APP_PHONE ? TR("مكالمة فائتة", "Missed call") : TR("مكالمة صوتية فائتة", "Missed voice call")));
  gLedLast = gSet.ledCol[LK_MISSED];
  if (gSet.ledOn) { ledColor(gLedLast); gLedUntil = millis() + 3000; }
  if (gScreen == S_CALL) return;
  if (gSet.peek && (gPower != P_ON || gScreen == S_HOME || gScreen == S_PEEK)) { showPeek(1, 0, app, who); return; }
  bool wasOff = gPower != P_ON;
  wake();
  if (wasOff || gScreen == S_HOME || gScreen == S_MENU || gScreen == S_APPLOG || gScreen == S_CALLLOG) redraw();
  else { char b[96]; snprintf(b, sizeof(b), TR("مكالمة فائتة: %s", "Missed call: %s"), who); pauseGames(); toast(b, C_RED); }
}

static void onCallLog(const uint8_t* d, uint32_t len) {
  if (len < 1) return;
  int cnt = d[0], k = 0;
  const uint8_t* p = d + 1; const uint8_t* end = d + len;
  while (k < cnt && k < CALLLOG_MAX && p + 7 <= end) {
    CallRec& c = gCalls[k];
    c.type = p[0]; c.when = proto::rd32(p + 1); c.secs = proto::rd16(p + 5); p += 7;
    copyStr(c.name, sizeof(c.name), p, end); p += strnlen((const char*)p, end - p) + 1;
    if (p > end) break;
    copyStr(c.num, sizeof(c.num), p, end); p += strnlen((const char*)p, end - p) + 1;
    k++;
  }
  gCallN = k;
  if (gScreen == S_CALLLOG) redraw();
}

static void onWeather(const uint8_t* d, uint32_t len) {
  if (len < 16) return;
  Weather w = {};
  w.t10 = (int16_t)proto::rd16(d); w.code = d[2]; w.hum = d[3]; w.wind10 = proto::rd16(d + 4);
  w.max10 = (int16_t)proto::rd16(d + 6); w.min10 = (int16_t)proto::rd16(d + 8); w.isDay = d[10]; w.updated = proto::rd32(d + 11);
  const uint8_t* p = d + 15; const uint8_t* end = d + len;
  copyStr(w.city, sizeof(w.city), p, end); p += strnlen((const char*)p, end - p) + 1;
  if (p < end) {
    int n = *p++;
    for (int i = 0; i < n && i < 6 && p + 4 <= end; i++, p += 4) { w.hours[i].hour = p[0]; w.hours[i].code = p[1]; w.hours[i].t10 = (int16_t)proto::rd16(p + 2); w.nh = i + 1; }
  }
  w.valid = true;
  gWx = w;
  if (gScreen == S_HOME || gScreen == S_WEATHER) redraw();
}

static void onImage(uint32_t len) {
  if (len < 9) return;
  gImgId = proto::rd32(gImg);
  gImgW = proto::rd16(gImg + 4); gImgH = proto::rd16(gImg + 6);
  gImgLen = len - 8;
  if (gImgW > SW || gImgH > 400) { gImgId = 0; return; }
  if (gImgFailId == gImgId) { gImgFailId = 0; gImgFails = 0; }
  if (gScreen == S_DETAIL && gCurId == gImgId) {
    Notif* n = findN(gCurId);
    if (n) { layoutDetail(*n); drawContent(); }
  }
}

static void onFrame(uint8_t type, const uint8_t* d, uint32_t len) {
  switch (type) {
    case proto::P_NOTIF: onNotif(d, len); break;
    case proto::P_IMAGE: onImage(len); break;
    case proto::P_CALL: onCallFrame(d, len); break;
    case proto::P_MISSED: onMissed(d, len); break;
    case proto::P_CALLLOG: onCallLog(d, len); break;
    case proto::P_WEATHER: onWeather(d, len); break;
    case proto::P_MSG: onChatMsg(d, len); break;
    case proto::P_AVATAR: if (len > 4) { uint32_t id = proto::rd32(d); avatarStore(id, d + 4, len - 4); chatAvatarSave(id, d + 4, len - 4);
                            if (gScreen == S_CHATS || gScreen == S_CHAT) gNeedRedraw = true;
                            if (gScreen == S_LIST || gScreen == S_PEEK || gScreen == S_APPLOG || (gScreen == S_DETAIL && gCurId == id)) gNeedRedraw = true; } break;
    case proto::P_INFO: if (len) { copyStr(gPhoneVer, sizeof(gPhoneVer), d, d + len); if (gScreen == S_ABOUT) redraw(); } break;
    case proto::P_NO_IMAGE:
      if (len >= 4) {
        uint32_t id = proto::rd32(d);
        if (gImgFailId != id) { gImgFailId = id; gImgFails = 0; }
        gImgFails++; gImgFailAt = millis();
        if (gImgAskedId == id) gImgAskedId = 0;
        if (gScreen == S_DETAIL && gCurId == id) drawContent();
      }
      break;
    case proto::P_REMOVE:
      if (len >= 4) {
        uint32_t id = proto::rd32(d);
        removeN(id);
        if (gScreen == S_DETAIL && gCurId == id) go(S_HOME);
        else if (gScreen == S_PEEK && gPeekKind == 0 && gPeekId == id) go(S_HOME);
        else if (gScreen == S_HOME || gScreen == S_LIST) redraw();
      }
      break;
    case proto::P_QUICK: {
      gQuickN = 0;
      const char* p = (const char*)d; const char* end = p + len;
      while (p < end && gQuickN < MAX_QUICK) {
        size_t l = strnlen(p, end - p);
        if (l) strlcpy(gQuick[gQuickN++], p, QUICK_CAP);
        p += l + 1;
      }
      if (gScreen == S_QUICK) redraw();
      break;
    }
    case proto::P_TIME:
      if (len >= 8) {
        gEpochBase = proto::rd32(d); gEpochMillis = millis(); gUtcOffset = (int32_t)proto::rd32(d + 4);
        if (gScreen == S_HOME) redraw();
      }
      break;
    case proto::P_REPLY_RESULT:
      if (len >= 5) {
        if (gScreen == S_DETAIL || gScreen == S_HOME) redraw();
        toast(d[4] ? TR("تم إرسال الرد", "Reply sent") : TR("لم يقبل التطبيق الرد", "The app refused the reply"), d[4] ? C_GREEN : C_RED);
      }
      break;
  }
}

// stream -> frames
static uint8_t gHdr[6];
static int gHdrN = 0;
static uint32_t gNeed = 0, gGot = 0;
static uint8_t* gDst = nullptr;
static uint8_t gSmall[TEXT_CAP + TITLE_CAP + APPNAME_CAP + 64];

static void feed(const uint8_t* d, size_t n) {
  size_t i = 0;
  while (i < n) {
    if (gHdrN < 6) {
      uint8_t b = d[i++];
      if (gHdrN == 0 && b != proto::MAGIC) continue;
      gHdr[gHdrN++] = b;
      if (gHdrN == 6) {
        gNeed = proto::rd32(gHdr + 2); gGot = 0;
        if (gHdr[1] == proto::P_IMAGE) { gImgId = 0; gDst = (gNeed <= IMG_CAP + 8) ? gImg : nullptr; }
        else gDst = (gNeed <= sizeof(gSmall)) ? gSmall : nullptr;
        if (gNeed == 0) { onFrame(gHdr[1], gSmall, 0); gHdrN = 0; }
      }
      continue;
    }
    size_t k = n - i;
    if (k > gNeed - gGot) k = gNeed - gGot;
    if (gDst) memcpy(gDst + gGot, d + i, k);
    gGot += k; i += k;
    if (gGot == gNeed) {
      if (gDst) onFrame(gHdr[1], gDst, gNeed);
      gHdrN = 0;
    }
  }
}

// ======================================================================= touch
static int gStartX, gStartY, gLastX, gLastY, gDragAcc;
static uint32_t gLastScrollDraw = 0;

static void onSwipeUp() {
  if (gScreen == S_PEEK) {
    gPeekDim = false; bl::set(gSet.brightness);
    if (gPeekKind == 0 && findN(gPeekId)) requireUnlock(S_DETAIL, gPeekId);
    else if (gPeekKind == 1) { if (gPeekApp == proto::APP_PHONE) openCallLog(); else { gLogApp = gPeekApp; requireUnlock(S_APPLOG); } }
    else go(S_HOME);
  } else if (gScreen == S_HOME) { gListTop = 0; requireUnlock(S_LIST); }
}

static void onTap(int x, int y) {
  int b = hitBtn(x, y);
  switch (gScreen) {
    case S_HOME:
      if (b == B_OPEN_MENU) {                 // double tap on the clock: screen off (like the BOOT button)
        static uint32_t lastTap = 0;
        if (millis() - lastTap < 450) { lastTap = 0; screenOff(); } else lastTap = millis();
      }
      else if (b == B_OPEN_LIST) { if (callBannerActive() && x < 44) go(S_CALL); else { gListTop = 0; requireUnlock(S_LIST); } }
      else if (y > 140) openWeather();
      break;
    case S_PEEK: break;                      // only a swipe up opens it (no accidental touches)
    case S_MENU: tapMenu(b); break;
    case S_SETTINGS: tapSettings(b); break;
    case S_SETTINGS2: tapSettings2(b); break;
    case S_PIN: tapPin(b); break;
    case S_CALC: tapCalc(b); break;
    case S_MEMORY: tapMemory(b); break;
    case S_CALL: tapCall(b); break;
    case S_APPLOG: tapAppLog(b); break;
    case S_CALLLOG: tapCallLog(b); break;
    case S_LED: tapLed(b); break;
    case S_ABOUT: if (b == B_BACK) go(S_MENU); break;
    case S_WEATHER: tapWeather(b); break;
    case S_GAMES: tapGames(b); break;
    case S_BLOCKS: tapBlocks(b); break;
    case S_GEMS: tapGems(b, x, y); break;
    case S_RACE: tapRace(b); break;
    case S_DIAL: tapDial(b); break;
    case S_CHATS: tapChats(b); break;
    case S_CHAT: tapChat(b); break;
    case S_LIST: {
      Notif* s[MAX_NOTIFS]; int k = sortedN(s); int ROWS = listRows();
      if (b == B_BACK) go(S_MENU);
      else if (b == B_UP) { gListTop -= ROWS; if (gListTop < 0) gListTop = 0; drawList(); }
      else if (b == B_DOWN) { if (gListTop + ROWS < k) gListTop += ROWS; drawList(); }
      else if (b == B_CLEAR) { for (int i = 0; i < k; i++) { sendDismiss(s[i]->id); s[i]->used = false; } go(S_HOME); }
      else if (b >= B_ROW0 && b < B_ROW0 + ROWS && gListTop + (b - B_ROW0) < k) openDetail(s[gListTop + b - B_ROW0]->id, false);
      break;
    }
    case S_DETAIL:
      if (b == B_BACK) go(S_LIST);
      else if (b == B_UP || b == B_DOWN) {
        gScroll += (b == B_UP ? -1 : 1) * (CH - LH);
        if (gScroll > maxScroll()) gScroll = maxScroll();
        if (gScroll < 0) gScroll = 0;
        drawContent();
      } else if (b == B_DEL) { sendDismiss(gCurId); removeN(gCurId); go(S_LIST); }
      else if (b == B_REPLY) go(S_QUICK);
      break;
    case S_QUICK:
      if (b == B_BACK) go(S_DETAIL);
      else if (b == B_WRITE) { gKb = KB_AR; go(S_KEYS); }
      else if (b >= B_QUICK0 && b < B_QUICK0 + gQuickN) sendReply(gQuick[b - B_QUICK0]);
      break;
    case S_KEYS:
      if (b == K_CANCEL) { go(findN(gCurId) ? S_DETAIL : S_HOME); }
      else if (b == K_SEND) sendReply(gCompose);
      else if (b == K_BKSP) { composeBackspace(); drawComposeArea(); }
      else if (b == K_SPACE) { composeAppend(" "); drawComposeArea(); }
      else if (b == K_LANG) { gKb = (gKb == KB_EN) ? KB_AR : KB_EN; drawKeyboard(); }
      else if (b == K_NUM) { gKb = (gKb == KB_NUM) ? KB_EMOJI : (gKb == KB_EMOJI ? KB_AR : KB_NUM); drawKeyboard(); }
      else if (b >= K_KEY0 && b < K_KEY0 + 4) {
        int r = b - K_KEY0, c = keyCol(r, x);
        composeAppend(keyAt(r, c));
        drawComposeArea();
        // short visual feedback on the key
        int kx = keyX(r, c), ky = KY0 + r * KH, kw = keyW();
        tft.drawRoundRect(kx + 1, ky + 1, kw - 2, KH - 2, 5, C_GREEN);
        delay(60);
        tft.drawRoundRect(kx + 1, ky + 1, kw - 2, KH - 2, 5, C_KEY);
      }
      break;
  }
}

static void onDrag(int dy) {
  gDragAcc += dy;
  if (gScreen == S_DETAIL) {
    if (millis() - gLastScrollDraw < 70) return;
    int ns = gScroll - gDragAcc;
    if (ns > maxScroll()) ns = maxScroll();
    if (ns < 0) ns = 0;
    gDragAcc = 0;
    if (ns != gScroll) { gScroll = ns; drawContent(); gLastScrollDraw = millis(); }
  } else if (gScreen == S_CHAT) {
    if (millis() - gLastScrollDraw < 70) return;
    if (gDragAcc) { chatDrag(gDragAcc); gDragAcc = 0; gLastScrollDraw = millis(); }
  } else if (gScreen == S_CHATS) {
    Chat* cs[CHAT_N]; int k = chatsFor(gChatsApp, cs), rows = chatRows(), rh = chatRowH();
    if (gDragAcc <= -rh / 2 && gListTop + rows < k) { gListTop++; gDragAcc = 0; redraw(); }
    else if (gDragAcc >= rh / 2 && gListTop > 0) { gListTop--; gDragAcc = 0; redraw(); }
  } else if (gScreen == S_LIST || gScreen == S_APPLOG || gScreen == S_CALLLOG) {
    int k, rows, rh;
    if (gScreen == S_LIST) { Notif* s[MAX_NOTIFS]; k = sortedN(s); rows = listRows(); rh = listRowH(); }
    else { k = logCount(); rows = logRows(); rh = logRowH(); }
    if (gDragAcc <= -rh / 2 && gListTop + rows < k) { gListTop++; gDragAcc = 0; redraw(); }
    else if (gDragAcc >= rh / 2 && gListTop > 0) { gListTop--; gDragAcc = 0; redraw(); }
  }
}

static void pollTouch() {
  uint16_t x, y;
  bool t = tft.getTouch(&x, &y);
  // resistive touch bounces when the finger lifts: a release counts only after it stays released for a moment,
  // and contact that comes back before that is the same press (one tap = one key in the calculator)
  static uint32_t relAt = 0;
  if (t && gDown && relAt) relAt = 0;
  if (!t && gDown) {
    if (!relAt) { relAt = millis() | 1; return; }
    if (millis() - relAt < TOUCH_RELEASE_MS) return;
    relAt = 0;
  }
  if (t && !gDown) {
    gDown = true; gMoved = false; gStartX = gLastX = x; gStartY = gLastY = y; gDragAcc = 0;
    gWakeTouch = gPower != P_ON;          // first touch on a dark screen only wakes it
    gConsumed = false;
    wake();
    if (!gWakeTouch && (gScreen == S_BLOCKS || gScreen == S_RACE)) gConsumed = gameTouchDown(x, y);   // games react on press
  } else if (t && gDown) {
    gLastActivity = millis();
    if (abs((int)y - gStartY) > 12 || abs((int)x - gStartX) > 12) gMoved = true;
    bool scroll = gScreen == S_DETAIL || gScreen == S_LIST || gScreen == S_APPLOG || gScreen == S_CALLLOG || gScreen == S_CHATS || gScreen == S_CHAT;
    if (gMoved && !gWakeTouch && !gConsumed && scroll) onDrag((int)y - gLastY);
    gLastX = x; gLastY = y;
  } else if (!t && gDown) {
    gDown = false;
    if (gWakeTouch || gConsumed) return;
    int dx = gLastX - gStartX, dy = gLastY - gStartY;
    if (gMoved) {
      if (dy < -50 && abs(dy) > abs(dx)) onSwipeUp();
      else if (dy > 50 && abs(dy) > abs(dx) && gScreen == S_HOME) go(S_MENU);   // pull down: menu
      return;
    }
    if (gToastUntil) { gToastUntil = 0; redraw(); }
    onTap(gStartX, gStartY);
  }
}

// ======================================================================= setup / loop
static void calibrate(bool force) {
  uint16_t cal[8];
  // the calibration does not depend on the screen direction (LovyanGFX applies the rotation after it)
  bool have = prefs.getBytes("cal", cal, sizeof(cal)) == sizeof(cal);
  if (!have && (prefs.getBytes("cal1", cal, sizeof(cal)) == sizeof(cal) || prefs.getBytes("cal3", cal, sizeof(cal)) == sizeof(cal))) {
    prefs.putBytes("cal", cal, sizeof(cal)); have = true;      // from version 0.2
  }
  if (have && !force) { tft.setTouchCalibrate(cal); return; }
  tft.fillScreen(C_BG);
  ui::textCenter(tft, 10, SH / 2 - 30, SW - 20, F_BODY, TR("معايرة اللمس", "Touch calibration"), C_FG, C_BG);
  ui::textCenter(tft, 10, SH / 2 + 4, SW - 20, F_SMALL, TR("المس طرف كل سهم بالترتيب", "Touch the tip of each arrow in turn"), C_MUTED, C_BG);
#if CONFIG_AUTOSTART_ARDUINO
  disableLoopWDT();
#endif
  tft.calibrateTouch(cal, C_GREEN, C_BG, 18);
#if CONFIG_AUTOSTART_ARDUINO
  enableLoopWDT();
#endif
  prefs.putBytes("cal", cal, sizeof(cal));
  tft.setTouchCalibrate(cal);
}

static void applyRotation() {
  tft.setRotation(ROTS[gSet.rot & 3]);
  applyLayout();
  kbLayout();
  if (gImgId && gImgW > SW - 4) gImgId = 0;
}

void appSetup() {
  Serial.begin(115200);
  pinMode(LED_R_PIN, OUTPUT); pinMode(LED_G_PIN, OUTPUT); pinMode(LED_B_PIN, OUTPUT);
  led(false, false, false);
  pinMode(AMP_EN_PIN, OUTPUT); digitalWrite(AMP_EN_PIN, !AMP_EN_ON);

  C_BG = rgb(16, 20, 28); C_CARD = rgb(28, 36, 48); C_CARD2 = rgb(44, 54, 70); C_FG = rgb(240, 244, 250);
  C_MUTED = rgb(152, 162, 179); C_GREEN = rgb(61, 220, 132); C_BLUE = rgb(96, 165, 250); C_RED = rgb(248, 113, 113);
  C_YELLOW = rgb(251, 191, 36); C_KEY = rgb(36, 46, 62); C_WA = rgb(37, 211, 102); C_MSN = rgb(0, 132, 255);
  C_PURPLE = rgb(170, 90, 240); C_LIME = rgb(198, 255, 60); C_WHITE = rgb(255, 255, 255); C_BLACK = 0;

  tft.init();
  prefs.begin("notifywatch", false);
  loadSettings();
  applyRotation();
  bl::set(gSet.brightness);
  tft.fillScreen(C_BG);
  pinMode(WAKE_BUTTON_PIN, INPUT_PULLUP);
  analogSetPinAttenuation(BAT_ADC_PIN, ADC_11db);
  batteryPoll(true);
  Serial.printf("[boot] %s %s, reset reason %d\n", PRODUCT_NAME, FW_VERSION, (int)esp_reset_reason());
  // touch the screen while it starts to calibrate again
  drawLatin(SW / 2, SH / 2 - 30, PRODUCT_NAME, C_LIME, C_BG, middle_center, &fonts::FreeSansBold12pt7b);
  ui::textCenter(tft, 10, SH / 2 + 10, SW - 20, F_SMALL, TR("المس الشاشة الآن لإعادة معايرة اللمس", "Touch the screen now to calibrate again"), C_MUTED, C_BG);
  bool force = false;
  for (int i = 0; i < 15 && !force; i++) { uint16_t x, y; if (tft.getTouch(&x, &y)) force = true; delay(100); }
  calibrate(force);

  gImg = (uint8_t*)malloc(IMG_CAP + 8);
  gAv = (Avatar*)calloc(AVATAR_N, sizeof(Avatar));
  chatsBegin();
#ifndef LGFX_SDL
  Serial.printf("[boot] free heap %u, largest block %u\n", (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getMaxAllocHeap());
#endif
  for (int i = 0; i < 6; i++) strlcpy(gQuick[i], DEFAULT_QUICK[i], QUICK_CAP);
  gQuickN = 6;

  ble::begin(DEVICE_NAME);
  gLastActivity = millis();
  go(S_HOME);
#if CONFIG_AUTOSTART_ARDUINO
  enableLoopWDT();   // if anything ever hangs, the board restarts by itself instead of staying dark
#endif
}

// ----------------------------------------------------------------------- battery
// The board charges the LiPo itself and gives its voltage (through a divider) on IO34. There is no
// "charging" signal, so charging is worked out from the voltage going up; the time to full is an estimate.
static void batteryPoll(bool force) {
  static uint32_t last = 0, trendAt = 0;
  static float ema = 0, trendV = 0, slope = 0;     // slope: volts per minute
  static float low = 9, peak = 0;                  // lowest while on battery, highest while charging
  uint32_t now = millis();
  if (!force && now - last < 1000) return;
  last = now;
  uint32_t mv = 0; for (int i = 0; i < 16; i++) mv += analogReadMilliVolts(BAT_ADC_PIN);
  float v = mv / 16.0f / 1000.0f * BAT_DIVIDER;
  ema = ema == 0 ? v : ema * 0.7f + v * 0.3f;
  if (!trendAt) { trendAt = now; trendV = ema; }
  if (now - trendAt >= 60000) {                     // once a minute: the trend, for the time to full
    float s1 = (ema - trendV) / ((now - trendAt) / 60000.0f);
    slope = slope == 0 ? s1 : slope * 0.6f + s1 * 0.4f;
    trendAt = now; trendV = ema;
  }
  Battery b = gBat;
  b.present = ema > 2.8f;
  b.mv = (uint16_t)(ema * 1000);
  // Plugging the charger lifts the voltage at once, unplugging drops it at once: react to a small step
  // (BAT_STEP_V) away from the lowest / highest value seen in the current state.
  if (!b.charging) {
    if (ema < low) low = ema;
    if (ema > low + BAT_STEP_V || ema > 4.23f) { b.charging = true; peak = ema; slope = 0; trendAt = now; trendV = ema; }
  } else {
    if (ema > peak) peak = ema;
    if (ema < peak - BAT_STEP_V) { b.charging = false; low = ema; slope = 0; trendAt = now; trendV = ema; }
  }
  float rest = b.charging ? ema - 0.08f : ema;                    // the charger lifts the reading
  static const float V[12] = { 3.30f, 3.50f, 3.61f, 3.67f, 3.71f, 3.75f, 3.79f, 3.85f, 3.92f, 4.00f, 4.10f, 4.18f };
  static const uint8_t PCT[12] = { 0, 5, 10, 20, 30, 40, 50, 60, 70, 80, 90, 100 };
  int p = 100;
  if (rest <= V[0]) p = 0;
  else for (int i = 1; i < 12; i++) if (rest < V[i]) { p = PCT[i - 1] + (int)((rest - V[i - 1]) / (V[i] - V[i - 1]) * (PCT[i] - PCT[i - 1])); break; }
  bool stateChanged = b.charging != gBat.charging;
  if (gBat.present && !force && !stateChanged && abs(p - gBat.pct) < 2) p = gBat.pct;   // no flicker
  b.pct = p;
  b.full = b.charging && ema >= 4.17f && slope < 0.002f && slope != 0;
  b.minsToFull = -1;
  if (b.charging && !b.full && slope > 0.001f) { int m = (int)((4.18f - ema) / slope) + 20; b.minsToFull = m < 1 ? 1 : (m > 600 ? 600 : m); }
  bool changed = b.present != gBat.present || stateChanged || b.pct != gBat.pct || b.minsToFull != gBat.minsToFull || b.full != gBat.full;
  gBat = b;
  if (changed && gScreen == S_HOME && gPower == P_ON) drawHomeStatus();
}

// BOOT button (IO0): switches the screen on, or off when it is on.
static void pollBoot() {
  static bool prev = true;
  static uint32_t lastChange = 0;
  bool up = digitalRead(WAKE_BUTTON_PIN);
  if (up == prev || millis() - lastChange < 40) return;
  prev = up; lastChange = millis();
  if (up) return;                         // act on press
  if (gPower != P_ON) { if (gScreen == S_PEEK) { gPeekDim = false; gScreen = S_HOME; } wake(); return; }
  if (gScreen == S_CALL) { gLastActivity = millis(); return; }
  screenOff();
}

void appLoop() {
  static uint8_t buf[1024];
  size_t n;
  int guard = 0;
  while ((n = ble::read(buf, sizeof(buf))) > 0 && guard++ < 16) {
    feed(buf, n);
#ifndef LGFX_SDL
    feedLoopWDT();
#endif
  }

  // connection changes
  bool c = ble::connected();
  if (c != gWasConnected) {
    gWasConnected = c;
    if (c) { uint8_t v = proto::VERSION; delay(50); ble::sendFrame(proto::W_HELLO, &v, 1); }
    if (gScreen == S_HOME) drawHomeStatus();
  }

  pollTouch();
  pollBoot();
  batteryPoll(false);
  memTick();
  callTick();
  chatsTick();
  gamesTick();

  uint32_t now = millis();
  if (gToastUntil && (int32_t)(now - gToastUntil) > 0) { gToastUntil = 0; redraw(); }
  if (gNeedRedraw) redraw();

  // clock
  static uint32_t lastMin = 0;
  if (timeKnown() && nowEpoch() / 60 != lastMin) {
    lastMin = nowEpoch() / 60;
    if (gScreen == S_HOME) drawClock();
    else if (gScreen == S_PEEK) drawPeek();
  }

  // waiting for a picture? ask again now and then
  if (gScreen == S_DETAIL) { Notif* d = findN(gCurId); if (d) requestImageIfNeeded(*d); }

  // backlight: dim 10 s before switching off (offSec 0 = never; a running game keeps it on)
  int32_t idle = (int32_t)(now - gLastActivity);
  if (idle < 0) idle = 0;
  uint16_t offSec = gSet.offSec;
  if (gScreen == S_PEEK && (!offSec || offSec > 20)) offSec = 20;     // a lit message goes dark again by itself
  if (offSec && !gameRunning()) {
    int32_t offMs = (int32_t)offSec * 1000, dimMs = offMs > 20000 ? offMs - 10000 : offMs / 2;
    if (gPower == P_ON && idle > dimMs) { uint8_t cb = curBright(); bl::set(BRIGHT_DIM < cb ? BRIGHT_DIM : cb / 2); gPower = P_DIM; Serial.println("[power] dim"); }
    if (gPower == P_DIM && idle > offMs) screenOff();
  }

  // LED: colour flash on arrival, then a short blink every 3 s while something is unread
  if (!gCallActive) {
    if (gLedUntil && (int32_t)(now - gLedUntil) > 0) { gLedUntil = 0; led(false, false, false); }
    if (!gLedUntil) {
      bool pending = gSet.ledOn && (unreadCount() > 0 || missedUnread(proto::APP_WHATSAPP) || missedUnread(proto::APP_MESSENGER) || missedUnread(proto::APP_PHONE));
      static bool lit = false;
      bool want = pending && (now % 3000) < 150;
      if (want != lit) { lit = want; if (want) ledColor(gLedLast); else led(false, false, false); }
    }
  }
  delay(gameRunning() ? 1 : 5);
}
