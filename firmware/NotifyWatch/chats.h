// chats.h - WhatsApp / Messenger conversations kept on the watch: one row per chat, and a chat page with
// every message of that person / group in bubbles, like the real app. Included by app.cpp after extra_screens.h.
#pragma once

enum : uint8_t { CK_IN = 0, CK_OUT = 1, CK_MISSED_VOICE = 2, CK_MISSED_VIDEO = 3 };   // = proto::MK_*
static void copyStr(char* dst, size_t cap, const uint8_t* src, const uint8_t* end);

// ----------------------------------------------------------------------- storage (LittleFS on the "spiffs" partition)
// /chats.idx      the chat list (array of Chat)
// /c/<key>.bin    the messages of one chat, appended (ChatMsg records, oldest first)
// /a/<key>.jpg    the chat's picture (48 x 48 JPEG from the phone)
// Everything stays on the watch until it is deleted on the watch, also after a restart.
#ifdef LGFX_SDL
#include <sys/stat.h>
#include <unistd.h>
static const char* FS_ROOT = "/tmp/sim/fs";
static void fsPath(const char* p, char* out, size_t n) { snprintf(out, n, "%s%s", FS_ROOT, p); }
static bool fsBegin() { char d[64]; mkdir(FS_ROOT, 0755); fsPath("/c", d, sizeof d); mkdir(d, 0755); fsPath("/a", d, sizeof d); mkdir(d, 0755); return true; }
static long fsRead(const char* p, void* buf, size_t max, size_t off = 0) { char f[96]; fsPath(p, f, sizeof f); FILE* h = fopen(f, "rb"); if (!h) return -1; fseek(h, off, SEEK_SET); long n = fread(buf, 1, max, h); fclose(h); return n; }
static bool fsWrite(const char* p, const void* buf, size_t n, bool append = false) { char f[96]; fsPath(p, f, sizeof f); FILE* h = fopen(f, append ? "ab" : "wb"); if (!h) return false; bool ok = fwrite(buf, 1, n, h) == n; fclose(h); return ok; }
static long fsSize(const char* p) { char f[96]; fsPath(p, f, sizeof f); struct stat st; return stat(f, &st) == 0 ? (long)st.st_size : -1; }
static void fsRemove(const char* p) { char f[96]; fsPath(p, f, sizeof f); unlink(f); }
#else
#include <LittleFS.h>
static bool gFsOk = false;
static bool fsBegin() {
  gFsOk = LittleFS.begin(true);                 // formats the partition the first time
  if (gFsOk) { if (!LittleFS.exists("/c")) LittleFS.mkdir("/c"); if (!LittleFS.exists("/a")) LittleFS.mkdir("/a"); }
  Serial.printf("[fs] %s, %u of %u bytes used\n", gFsOk ? "ok" : "FAILED", gFsOk ? (unsigned)LittleFS.usedBytes() : 0, gFsOk ? (unsigned)LittleFS.totalBytes() : 0);
  return gFsOk;
}
static long fsRead(const char* p, void* buf, size_t max, size_t off = 0) {
  if (!gFsOk || !LittleFS.exists(p)) return -1;
  File f = LittleFS.open(p, "r"); if (!f) return -1;
  if (off) f.seek(off);
  long n = f.read((uint8_t*)buf, max); f.close(); return n;
}
static bool fsWrite(const char* p, const void* buf, size_t n, bool append = false) {
  if (!gFsOk) return false;
  File f = LittleFS.open(p, append ? "a" : "w"); if (!f) return false;
  bool ok = f.write((const uint8_t*)buf, n) == n; f.close(); return ok;
}
static long fsSize(const char* p) { if (!gFsOk || !LittleFS.exists(p)) return -1; File f = LittleFS.open(p, "r"); long n = f ? (long)f.size() : -1; if (f) f.close(); return n; }
static void fsRemove(const char* p) { if (gFsOk && LittleFS.exists(p)) LittleFS.remove(p); }
#endif

static const int CHAT_HASH_N = 32;            // recent message fingerprints per chat: the phone sends a message again
struct Chat { bool used; uint8_t app, lastKind, hpos; uint16_t unread, count; uint32_t key, nid, last, seq; char title[64]; char preview[72]; uint32_t hash[CHAT_HASH_N]; };
struct ChatMsg { uint32_t when; uint8_t kind; char who[40]; char text[300]; };
static const int CHAT_N = 24;                  // chats kept
static const int CHATMSG_N = 80;               // messages kept per chat (the oldest are dropped)
static const int CHATMSG_TRIM = 70;            // ... down to this many, when a chat goes past CHATMSG_N
static const uint32_t CHAT_IDX_MAGIC = 0x50574331;   // "PWC1"
static Chat gChats[CHAT_N];
static ChatMsg* gChatMsgs = nullptr;           // the messages of the open chat (CHATMSG_N, on the heap)
static int gChatMsgN = 0;
static uint32_t gChatMsgKey = 0xFFFFFFFF;      // which chat gChatMsgs holds
static uint8_t gChatsApp = proto::APP_WHATSAPP;
static uint32_t gChatKey = 0;
static int gChatScroll = 0, gChatContentH = 0;
static uint32_t gChatsDirtyAt = 0;             // the chat list changed: saved once the phone stops sending for a moment
static uint32_t gChatLastMsgAt = 0;            // last P_MSG (a reconnect brings a burst of them)

static void chatFile(uint32_t key, char* p, size_t n) { snprintf(p, n, "/c/%08lx.bin", (unsigned long)key); }
static void chatAvatarFile(uint32_t key, char* p, size_t n) { snprintf(p, n, "/a/%08lx.jpg", (unsigned long)key); }
static void chatsSave() {
  gChatsDirtyAt = 0;
  static uint8_t hdr[8]; proto::wr32(hdr, CHAT_IDX_MAGIC); proto::wr32(hdr + 4, sizeof(Chat));
  fsWrite("/chats.idx", hdr, 8);
  fsWrite("/chats.idx", gChats, sizeof(gChats), true);
}
static void chatsDirty() { gChatsDirtyAt = millis() | 1; }
static void chatsBegin() {
  gChatMsgs = (ChatMsg*)calloc(CHATMSG_N, sizeof(ChatMsg));
  fsBegin();
  uint8_t hdr[8];
  if (fsRead("/chats.idx", hdr, 8) == 8 && proto::rd32(hdr) == CHAT_IDX_MAGIC && proto::rd32(hdr + 4) == sizeof(Chat)) {
    if (fsRead("/chats.idx", gChats, sizeof(gChats), 8) != (long)sizeof(gChats)) memset(gChats, 0, sizeof(gChats));
  }
  for (auto& c : gChats) if (c.used) { if (c.seq >= gSeq) gSeq = c.seq + 1; char p[24]; chatFile(c.key, p, sizeof p); long sz = fsSize(p); c.count = sz > 0 ? sz / sizeof(ChatMsg) : 0; }
}
static void chatsTick() {
  if (!gChatsDirtyAt) return;
  uint32_t now = millis();
  if (now - gChatLastMsgAt > 1500 || now - gChatsDirtyAt > 20000) chatsSave();   // not in the middle of a burst
}

static Chat* chatFind(uint32_t key) { for (auto& c : gChats) if (c.used && c.key == key) return &c; return nullptr; }
static void chatDelete(uint32_t key) {
  Chat* c = chatFind(key); if (c) c->used = false;
  char p[24]; chatFile(key, p, sizeof p); fsRemove(p);
  chatAvatarFile(key, p, sizeof p); fsRemove(p);
  if (gChatMsgKey == key) { gChatMsgKey = 0xFFFFFFFF; gChatMsgN = 0; }
  chatsDirty();
}
// cuts a UTF-8 character that a fixed size buffer left half
static void utf8Fix(char* s) {
  int n = strlen(s), i = n;
  while (i > 0 && ((uint8_t)s[i - 1] & 0xC0) == 0x80) i--;
  if (i > 0) { uint8_t b = s[i - 1]; int need = b >= 0xF0 ? 4 : b >= 0xE0 ? 3 : b >= 0xC0 ? 2 : 1; if (n - (i - 1) < need) s[i - 1] = 0; }
}
static uint32_t msgHash(uint32_t when, uint8_t kind, const char* text) {
  uint32_t h = 2166136261u ^ when ^ ((uint32_t)kind << 24);
  for (const char* p = text; *p; p++) { h ^= (uint8_t)*p; h *= 16777619u; }
  return h ? h : 1;
}
// loads the messages of one chat into gChatMsgs, oldest first
static int chatLoad(uint32_t key) {
  if (gChatMsgKey == key) return gChatMsgN;
  if (!gChatMsgs) return 0;
  const long cap = CHATMSG_N * sizeof(ChatMsg);
  char p[24]; chatFile(key, p, sizeof p);
  long sz = fsSize(p);
  long n = fsRead(p, gChatMsgs, cap, sz > cap ? sz - cap : 0);    // the newest, when there are more
  gChatMsgN = n > 0 ? n / sizeof(ChatMsg) : 0;
  // by time (the phone can send an older message later); stable
  for (int i = 1; i < gChatMsgN; i++) for (int j = i; j > 0 && gChatMsgs[j].when < gChatMsgs[j - 1].when; j--) { ChatMsg t = gChatMsgs[j]; gChatMsgs[j] = gChatMsgs[j - 1]; gChatMsgs[j - 1] = t; }
  gChatMsgKey = key;
  return gChatMsgN;
}
// returns nullptr when the message is already there
static Chat* chatAdd(uint8_t app, uint32_t key, uint32_t nid, uint8_t kind, uint32_t when, const char* title, const char* who, const char* text) {
  Chat* c = chatFind(key);
  uint32_t h = msgHash(when, kind, text);
  if (c) { for (int i = 0; i < CHAT_HASH_N; i++) if (c->hash[i] == h) { if (nid) c->nid = nid; return nullptr; } }
  else {
    for (auto& x : gChats) if (!x.used) { c = &x; break; }
    if (!c) { c = &gChats[0]; for (auto& x : gChats) if (x.last < c->last) c = &x; chatDelete(c->key); }   // full: drop the oldest chat
    memset(c, 0, sizeof(*c)); c->used = true; c->key = key; c->app = app;
  }
  c->hash[c->hpos] = h; c->hpos = (c->hpos + 1) % CHAT_HASH_N;
  if (title && title[0]) strlcpy(c->title, title, sizeof(c->title));
  if (nid) c->nid = nid;
  c->seq = gSeq++;
  if (kind != CK_OUT) c->unread++;
  if (when >= c->last) {                       // the newest message gives the row's text
    c->last = when; c->lastKind = kind;
    if (kind == CK_MISSED_VOICE || kind == CK_MISSED_VIDEO) strlcpy(c->preview, kind == CK_MISSED_VIDEO ? TR("مكالمة فيديو فائتة", "Missed video call") : TR("مكالمة صوتية فائتة", "Missed voice call"), sizeof(c->preview));
    else if (who && who[0] && kind == CK_IN && strcmp(who, c->title)) snprintf(c->preview, sizeof(c->preview), "%s: %s", who, text);
    else strlcpy(c->preview, text, sizeof(c->preview));
    utf8Fix(c->preview);
  }
  ChatMsg m; memset(&m, 0, sizeof(m));
  m.when = when; m.kind = kind; strlcpy(m.who, who ? who : "", sizeof(m.who)); strlcpy(m.text, text ? text : "", sizeof(m.text));
  char p[24]; chatFile(key, p, sizeof p);
  if (!fsWrite(p, &m, sizeof(m), true)) {      // flash full: drop the oldest other chat and try once more
    Chat* old = nullptr; for (auto& x : gChats) if (x.used && x.key != key && (!old || x.last < old->last)) old = &x;
    if (old) { chatDelete(old->key); fsWrite(p, &m, sizeof(m), true); }
  }
  c->count++;
  if (c->count > CHATMSG_N) {                  // too long: keep the newest CHATMSG_TRIM
    gChatMsgKey = 0xFFFFFFFF; int n = chatLoad(key);
    int from = n > CHATMSG_TRIM ? n - CHATMSG_TRIM : 0;
    fsWrite(p, gChatMsgs + from, (n - from) * sizeof(ChatMsg));
    c->count = n - from; gChatMsgKey = 0xFFFFFFFF;
  }
  if (gChatMsgKey == key) gChatMsgKey = 0xFFFFFFFF;   // reload when shown
  chatsDirty();
  return c;
}
static int chatsFor(uint8_t app, Chat** out) {          // newest first
  int k = 0;
  for (auto& c : gChats) if (c.used && sameApp(c.app, app)) out[k++] = &c;
  for (int i = 1; i < k; i++) for (int j = i; j > 0 && out[j]->last > out[j - 1]->last; j--) { Chat* t = out[j]; out[j] = out[j - 1]; out[j - 1] = t; }
  return k;
}
static int chatsUnread(uint8_t app) { int n = 0; for (auto& c : gChats) if (c.used && sameApp(c.app, app)) n += c.unread; return n; }

// the chat's picture is kept on flash, so it is there after a restart too
static void chatAvatarSave(uint32_t nid, const uint8_t* jpg, uint32_t len) {
  if (!nid || !len || len > AVATAR_CAP) return;
  for (auto& c : gChats) if (c.used && c.nid == nid) { char p[24]; chatAvatarFile(c.key, p, sizeof p); fsWrite(p, jpg, len); }
}
static void chatIcon(const Chat& c, int cx, int cy, int r, uint16_t bg) {
  static uint8_t buf[AVATAR_CAP];
  char p[24]; chatAvatarFile(c.key, p, sizeof p);
  long n = fsRead(p, buf, sizeof(buf));
  if (n > 0) avatarDraw(buf, n, c.app, cx, cy, r, bg);
  else appIcon(c.app, cx, cy, r * 3 / 4 > 10 ? r * 3 / 4 : r, bg);
}
// the phone's notification for this chat, when it is still there (to reply)
static Notif* chatNotif(const Chat& c) {
  Notif* n = c.nid ? findN(c.nid) : nullptr;
  if (n && strncmp(n->title, c.title, strlen(c.title))) n = nullptr;       // the phone app restarted and the id is someone else's now
  return n;
}

// phone -> watch: one chat message (P_MSG)
static void onChatMsg(const uint8_t* d, uint32_t len) {
  if (len < 14) return;
  uint8_t app = d[0], kind = d[1];
  uint32_t when = proto::rd32(d + 2), key = proto::rd32(d + 6), nid = proto::rd32(d + 10);
  const uint8_t* p = d + 14; const uint8_t* end = d + len;
  static char title[64], who[40], text[300];
  copyStr(title, sizeof(title), p, end); p += strnlen((const char*)p, end - p) + 1; if (p > end) p = end;
  copyStr(who, sizeof(who), p, end);     p += strnlen((const char*)p, end - p) + 1; if (p > end) p = end;
  copyStr(text, sizeof(text), p, end);
  gChatLastMsgAt = millis();
  Chat* c = chatAdd(app, key, nid, kind, when, title, who, text);
#ifndef LGFX_SDL
  feedLoopWDT();                               // a burst of messages writes to flash for a while: not a hang
#endif
  if (!c) return;
  if (gScreen == S_CHATS && sameApp(gChatsApp, app)) gNeedRedraw = true;
  else if (gScreen == S_CHAT && gChatKey == key) { c->unread = 0; gChatScroll = 0; gNeedRedraw = true; }
}

// ----------------------------------------------------------------------- chat list
enum : uint8_t { CH_CLEAR = 12 };
static int chatRowH() { return gPortrait ? 62 : 56; }
static int chatRows() { return (SH - CT) / chatRowH(); }
static void openChats(uint8_t app) { gChatsApp = app; gListTop = 0; go(S_CHATS); }
static void drawChats() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  bool wa = isWa(gChatsApp);
  tft.fillRect(0, 0, SW, HEAD_H, C_CARD);
  appIcon(gChatsApp, SW - 22, HEAD_H / 2, 12, C_CARD);
  backButton();
  Chat* cs[CHAT_N]; int k = chatsFor(gChatsApp, cs);
  int tx = 80;
  if (k) { button(76, 0, 80, HEAD_H, TR("حذف الكل", "Clear"), C_CARD2, C_RED, CH_CLEAR); tx = 160; }
  const char* ttl = wa ? TR("واتساب", "WhatsApp") : TR("ماسنجر", "Messenger");
  if (textWidth(F_TITLE, ttl) <= SW - 40 - tx) ui::text(tft, tx, 0, SW - 40 - tx, F_TITLE, ttl, C_FG, C_CARD, gEn ? ALIGN_LEFT : ALIGN_RIGHT, gEn ? DIR_LTR : DIR_RTL);
  int RH = chatRowH(), ROWS = chatRows();
  if (gListTop > k - ROWS) gListTop = k - ROWS;
  if (gListTop < 0) gListTop = 0;
  for (int r = 0; r < ROWS; r++) {
    int i = gListTop + r, y = CT + r * RH;
    if (i >= k) break;
    Chat& c = *cs[i];
    tft.fillRoundRect(4, y + 1, SW - 8, RH - 3, 10, C_CARD);
    chatIcon(c, SW - 28, y + RH / 2, 19, C_CARD);
    char b[96];
    ui::ellipsize(F_SMALL, c.title, SW - 130, b, sizeof(b));
    ui::textAuto(tft, 70, y + 3, SW - 122, F_SMALL, b, C_FG, C_CARD);
    bool missed = c.lastKind == CK_MISSED_VOICE || c.lastKind == CK_MISSED_VIDEO;
    ui::ellipsize(F_SMALL, missed ? (c.lastKind == CK_MISSED_VIDEO ? TR("مكالمة فيديو فائتة", "Missed video call") : TR("مكالمة صوتية فائتة", "Missed voice call")) : c.preview, SW - 70, b, sizeof(b));
    if (missed) ui::text(tft, 10, y + RH - 28, SW - 62, F_SMALL, b, C_RED, C_CARD, gEn ? ALIGN_LEFT : ALIGN_RIGHT, gEn ? DIR_LTR : DIR_RTL);
    else ui::textAuto(tft, 10, y + RH - 28, SW - 62, F_SMALL, b, c.unread ? C_FG : C_MUTED, C_CARD);
    char t[16]; bool latin; fmtWhen(c.last, t, &latin);
    if (latin) drawTimeSmall(12, y + 14, t, c.unread ? C_GREEN : C_MUTED, C_CARD);
    else ui::text(tft, 8, y + 3, 50, F_SMALL, t, C_MUTED, C_CARD, ALIGN_LEFT, TDIR);
    if (c.unread) {
      char n[6]; snprintf(n, sizeof(n), "%d", c.unread > 99 ? 99 : c.unread);
      tft.fillCircle(SW - 12, y + 10, 8, C_GREEN);
      drawLatin(SW - 12, y + 10, n, C_BLACK, C_GREEN, middle_center, &fonts::Font0);
    }
    addBtn(4, y, SW - 8, RH, B_ROW0 + r);
  }
  if (k == 0) ui::textCenter(tft, 10, CT + 60, SW - 20, F_BODY, TR("لا توجد محادثات", "No chats yet"), C_MUTED, C_BG);
}
static void openChat(uint32_t key);
static void tapChats(int b) {
  if (b == B_BACK) { go(S_MENU); return; }
  Chat* cs[CHAT_N]; int k = chatsFor(gChatsApp, cs);
  if (b == CH_CLEAR) { for (int i = 0; i < k; i++) chatDelete(cs[i]->key); chatsSave(); drawChats(); return; }
  int i = gListTop + b - B_ROW0;
  if (b >= B_ROW0 && b < B_ROW0 + chatRows() && i < k) openChat(cs[i]->key);
}

// ----------------------------------------------------------------------- chat page (bubbles)
enum : uint8_t { CH_REPLY = 13, CH_DELETE = 14 };
static const int BUB_PAD = 6, BUB_LH = 24;
static int bubbleMaxW() { return SW * 78 / 100; }
// lays out one message: returns its height; fills the wrapped lines and the bubble width
static int bubbleLayout(const ChatMsg& m, bool group, ui::WLine* L, int* nl, int* bw) {
  const char* txt = m.text;
  char tmp[64];
  if (m.kind == CK_MISSED_VOICE || m.kind == CK_MISSED_VIDEO) {
    snprintf(tmp, sizeof(tmp), "📞 %s", m.kind == CK_MISSED_VIDEO ? TR("مكالمة فيديو فائتة", "Missed video call") : TR("مكالمة صوتية فائتة", "Missed voice call"));
    txt = tmp;
  }
  int maxW = bubbleMaxW() - 2 * BUB_PAD;
  *nl = ui::wrap(F_SMALL, txt, maxW, L, 16);
  int w = 0;
  for (int i = 0; i < *nl; i++) { int lw = ui::widthOf(F_SMALL, txt + L[i].off, L[i].len, L[i].rtl ? DIR_RTL : DIR_LTR); if (lw > w) w = lw; }
  bool showWho = group && m.kind == CK_IN && m.who[0];
  if (showWho) { int ww = ui::widthOf(F_SMALL, m.who, strlen(m.who), ui::isRtl(m.who) ? DIR_RTL : DIR_LTR); if (ww > w) w = ww > maxW ? maxW : ww; }
  if (w < 54) w = 54;                                  // room for the time
  *bw = w + 2 * BUB_PAD;
  return (showWho ? BUB_LH : 0) + *nl * BUB_LH + 16 + 2 * 4;
}
static const char* bubbleText(const ChatMsg& m, char* tmp, size_t n) {
  if (m.kind == CK_MISSED_VOICE || m.kind == CK_MISSED_VIDEO) {
    snprintf(tmp, n, "📞 %s", m.kind == CK_MISSED_VIDEO ? TR("مكالمة فيديو فائتة", "Missed video call") : TR("مكالمة صوتية فائتة", "Missed voice call"));
    return tmp;
  }
  return m.text;
}
static void drawChatBody() {
  Chat* c = chatFind(gChatKey);
  int top = CT, bottom = FOOT_Y - 2;
  tft.setClipRect(0, top, SW, bottom - top);
  tft.fillRect(0, top, SW, bottom - top, C_BG);
  if (!c) { tft.clearClipRect(); return; }
  bool group = false;
  int k = chatLoad(gChatKey);
  ChatMsg* ms[CHATMSG_N]; for (int i = 0; i < k; i++) ms[i] = &gChatMsgs[i];
  for (int i = 0; i < k; i++) if (ms[i]->kind == CK_IN && ms[i]->who[0] && strcmp(ms[i]->who, c->title)) group = true;
  static ui::WLine L[16];
  // total height, to start at the bottom (newest) like a chat app
  int total = 6;
  for (int i = 0; i < k; i++) { int nl, bw; total += bubbleLayout(*ms[i], group, L, &nl, &bw) + 6; }
  gChatContentH = total;
  int view = bottom - top, maxScroll = total > view ? total - view : 0;
  if (gChatScroll > maxScroll) gChatScroll = maxScroll;
  if (gChatScroll < 0) gChatScroll = 0;
  int y = top + 6 - (maxScroll - gChatScroll);        // gChatScroll 0 = the newest at the bottom
  char tmp[64];
  for (int i = 0; i < k; i++) {
    const ChatMsg& m = *ms[i];
    int nl, bw; int h = bubbleLayout(m, group, L, &nl, &bw);
    if (y + h >= top && y < bottom) {
      bool out = m.kind == CK_OUT, miss = m.kind == CK_MISSED_VOICE || m.kind == CK_MISSED_VIDEO;
      // incoming on the right, mine on the left (as WhatsApp shows them in Arabic); mirrored in English
      bool right = out ? gEn : !gEn;
      int x = right ? SW - 8 - bw : 8;
      uint16_t bg = out ? rgb(0, 92, 75) : (miss ? rgb(70, 30, 36) : C_CARD2);
      tft.fillRoundRect(x, y, bw, h, 10, bg);
      int ty = y + 4;
      if (group && m.kind == CK_IN && m.who[0]) {
        char w2[48]; ui::ellipsize(F_SMALL, m.who, bw - 2 * BUB_PAD, w2, sizeof(w2));
        uint32_t hsh = 0; for (const char* p = m.who; *p; p++) hsh = hsh * 31 + (uint8_t)*p;
        static const uint16_t NC[4] = { 0xFD20, 0x07FF, 0xF81F, 0xAFE5 };
        ui::text(tft, x + BUB_PAD, ty, bw - 2 * BUB_PAD, F_SMALL, w2, NC[hsh % 4], bg, ui::isRtl(w2) ? ALIGN_RIGHT : ALIGN_LEFT, ui::isRtl(w2) ? DIR_RTL : DIR_LTR);
        ty += BUB_LH;
      }
      const char* txt = bubbleText(m, tmp, sizeof(tmp));
      char line[320];
      for (int l = 0; l < nl; l++) {
        int len = L[l].len < 319 ? L[l].len : 319;
        memcpy(line, txt + L[l].off, len); line[len] = 0;
        ui::text(tft, x + BUB_PAD, ty, bw - 2 * BUB_PAD, F_SMALL, line, miss ? C_RED : C_FG, bg, L[l].rtl ? ALIGN_RIGHT : ALIGN_LEFT, L[l].rtl ? DIR_RTL : DIR_LTR);
        ty += BUB_LH;
      }
      char hm[12]; fmtHM(m.when, hm);
      tft.setFont(&fonts::Font0); int tw = tft.textWidth(hm);
      drawLatin(x + bw - BUB_PAD - tw, y + h - 9, hm, C_MUTED, bg, middle_left, &fonts::Font0);
    }
    y += h + 6;
  }
  tft.clearClipRect();
}
static void drawChat() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  Chat* c = chatFind(gChatKey);
  if (!c) { go(S_CHATS); return; }
  tft.fillRect(0, 0, SW, HEAD_H, C_CARD);
  chatIcon(*c, SW - 22, HEAD_H / 2, 15, C_CARD);
  char b[96]; ui::ellipsize(F_TITLE, c->title, SW - 120, b, sizeof(b));
  ui::text(tft, 80, 0, SW - 120, F_TITLE, b, C_FG, C_CARD, ui::isRtl(b) ? ALIGN_RIGHT : ALIGN_LEFT, ui::isRtl(b) ? DIR_RTL : DIR_LTR);
  backButton();
  drawChatBody();
  tft.fillRect(0, FOOT_Y, SW, FOOT_H, C_BG);
  int bw = gPortrait ? 56 : 70;
  arrowButton(SW - bw, FOOT_Y, bw, FOOT_H, true, B_UP);
  arrowButton(SW - 2 * bw, FOOT_Y, bw, FOOT_H, false, B_DOWN);
  Notif* rn = chatNotif(*c);
  bool canReply = rn && (rn->flags & proto::F_CAN_REPLY);
  int rw = (SW - 2 * bw) / 2;
  button(rw, FOOT_Y, rw, FOOT_H, TR("مسح", "Delete"), C_CARD2, C_RED, CH_DELETE);
  button(0, FOOT_Y, rw, FOOT_H, TR("رد", "Reply"), canReply ? C_GREEN : C_CARD2, canReply ? C_BG : C_MUTED, CH_REPLY);
  if (c->unread) { c->unread = 0; chatsDirty(); }
}
static void openChat(uint32_t key) { gChatKey = key; gChatScroll = 0; Chat* c = chatFind(key); if (c) { if (c->unread) { c->unread = 0; chatsDirty(); } Notif* n = chatNotif(*c); if (n) markHistRead(n->id); } go(S_CHAT); }
static void tapChat(int b) {
  Chat* c = chatFind(gChatKey);
  if (b == B_BACK) { go(S_CHATS); return; }
  if (!c) return;
  int step = CH - 40;
  if (b == B_UP) { gChatScroll += step; drawChatBody(); }
  else if (b == B_DOWN) { gChatScroll -= step; drawChatBody(); }
  else if (b == CH_DELETE) { chatDelete(gChatKey); chatsSave(); go(S_CHATS); }
  else if (b == CH_REPLY) {
    Notif* n = chatNotif(*c);
    if (n && (n->flags & proto::F_CAN_REPLY)) { gCurId = n->id; go(S_QUICK); }
    else toast(TR("الرد متاح عند وصول رسالة جديدة", "Reply works when a new message is on the phone"), C_MUTED);
  }
}
static void chatDrag(int dy) {
  gChatScroll += dy;            // dragging down shows older messages
  drawChatBody();
}
