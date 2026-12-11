// games.h - three original games for Pocket Watch: falling blocks ("مكعبات"), gem matching ("جواهر")
// and a top-down car race ("سباق"). Included by app.cpp after extra_screens.h.
#pragma once

enum : uint8_t { OV_A = 217, OV_B = 218, G_PAUSE = 219, OV_C = 220,
                 BK_LEFT = 232, BK_RIGHT = 233, BK_ROT = 234, BK_DROP = 235, GEM_BOARD = 245 };

static uint32_t rnd(uint32_t n) { return esp_random() % n; }
static uint16_t shade(uint16_t c, int k) { return k > 0 ? mix565(C_WHITE, c, k) : mix565(C_BLACK, c, -k); }

// ----------------------------------------------------------------------- shared pause / game over card
static void gameOverlay(const char* title, const char* sub, const char* a, const char* b, const char* c) {
  int w = SW - 40 < 250 ? SW - 40 : 250, h = 150, x = (SW - w) / 2, y = (SH - h) / 2;
  tft.fillRoundRect(x, y, w, h, 14, C_CARD2);
  tft.drawRoundRect(x, y, w, h, 14, C_PURPLE);
  ui::textCenter(tft, x + 8, y + 10, w - 16, F_TITLE, title, C_FG, C_CARD2);
  if (sub && *sub) ui::textCenter(tft, x + 8, y + 44, w - 16, F_SMALL, sub, C_YELLOW, C_CARD2);
  int n = c ? 3 : 2, bw = (w - 12) / n;
  // right to left: first choice on the right
  button(x + w - 6 - bw, y + h - 52, bw, 46, a, C_GREEN, C_BLACK, OV_A);
  button(x + w - 6 - 2 * bw, y + h - 52, bw, 46, b, C_KEY, C_FG, OV_B);
  if (c) button(x + 6, y + h - 52, bw, 46, c, C_KEY, C_FG, OV_C);
}
static void ctrlBtn(int x, int y, int w, int h, int kind, uint8_t id) {
  tft.fillRoundRect(x, y, w, h, 12, C_CARD2);
  int cx = x + w / 2, cy = y + h / 2;
  if (kind == 0) tft.fillTriangle(cx + 9, cy - 12, cx + 9, cy + 12, cx - 11, cy, C_FG);         // left
  if (kind == 1) tft.fillTriangle(cx - 9, cy - 12, cx - 9, cy + 12, cx + 11, cy, C_FG);         // right
  if (kind == 2) { tft.fillArc(cx, cy, 9, 13, 300, 210, C_FG); tft.fillTriangle(cx - 17, cy - 2, cx - 5, cy - 2, cx - 11, cy + 8, C_FG); }   // rotate
  if (kind == 3) { tft.fillTriangle(cx - 12, cy - 8, cx + 12, cy - 8, cx, cy + 6, C_FG); tft.fillRect(cx - 12, cy + 8, 24, 3, C_FG); } // drop
  if (kind == 4) { tft.fillRect(cx - 9, cy - 12, 7, 24, C_FG); tft.fillRect(cx + 2, cy - 12, 7, 24, C_FG); }                          // pause
  if (id) addBtn(x, y, w, h, id);
}
static void bestText(char* out, size_t n, uint32_t score, uint32_t best, bool isNew) {
  if (isNew) snprintf(out, n, TR("رقم قياسي جديد %u", "New record %u"), (unsigned)score);
  else snprintf(out, n, TR("النقاط %u - الأفضل %u", "Score %u - best %u"), (unsigned)score, (unsigned)best);
}

// ======================================================================= FALLING BLOCKS
static const uint16_t BK_SHAPES[7][4] = {
  { 0x0F00, 0x2222, 0x00F0, 0x4444 },   // I
  { 0x6600, 0x6600, 0x6600, 0x6600 },   // O
  { 0x4E00, 0x4640, 0x0E40, 0x4C40 },   // T
  { 0x6C00, 0x4620, 0x06C0, 0x8C40 },   // S
  { 0xC600, 0x2640, 0x0C60, 0x4C80 },   // Z
  { 0x8E00, 0x6440, 0x0E20, 0x44C0 },   // J
  { 0x2E00, 0x4460, 0x0E80, 0xC440 },   // L
};
static uint16_t bkColor(int i) {
  static const uint8_t P[7][3] = { {0, 200, 220}, {250, 200, 30}, {170, 90, 240}, {60, 210, 110}, {240, 80, 90}, {70, 120, 250}, {250, 140, 40} };
  return rgb(P[i][0], P[i][1], P[i][2]);
}
static const int BK_W = 10, BK_H = 20;
static uint8_t bkBoard[BK_H][BK_W];      // 0 empty, 1..7 piece colour + 1
static uint8_t bkShown[BK_H][BK_W];      // what is on the screen (8..14 = ghost), 0xFF = unknown
static int bkPiece, bkRot, bkX, bkY, bkNext, bkLevel = 1;
static uint32_t bkScore = 0, bkLines = 0, bkFallAt = 0;
static uint8_t bkState = 0;               // 0 none, 1 running, 2 paused, 3 over
static bool bkNewBest = false;
static int bkHeld = 0; static uint32_t bkHoldAt = 0;

static int bkS() { return gPortrait ? 12 : 11; }
static int bkFX() { return gPortrait ? 60 : 105; }
static int bkFY() { return gPortrait ? 4 : 9; }

static bool bkCell(int p, int rot, int r, int c) { return BK_SHAPES[p][rot & 3] & (0x8000 >> (r * 4 + c)); }
static bool bkFits(int p, int rot, int x, int y) {
  for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (bkCell(p, rot, r, c)) {
    int col = x + c, row = y + r;
    if (col < 0 || col >= BK_W || row >= BK_H) return false;
    if (row >= 0 && bkBoard[row][col]) return false;
  }
  return true;
}
static int bkGhostY() { int y = bkY; while (bkFits(bkPiece, bkRot, bkX, y + 1)) y++; return y; }
static uint32_t bkInterval() { int v = 800 - (bkLevel - 1) * 70; return v < 100 ? 100 : v; }

static void bkBlock(int x, int y, int s, uint16_t c) {
  tft.fillRect(x, y, s, s, c);
  tft.drawFastHLine(x, y, s, shade(c, 7)); tft.drawFastVLine(x, y, s, shade(c, 7));
  tft.drawFastHLine(x, y + s - 1, s, shade(c, -7)); tft.drawFastVLine(x + s - 1, y, s, shade(c, -7));
  tft.fillRect(x + 3, y + 3, s > 10 ? 3 : 2, s > 10 ? 3 : 2, shade(c, 9));
}
static void bkDrawField() {
  uint8_t want[BK_H][BK_W];
  memcpy(want, bkBoard, sizeof(want));
  if (bkState == 1 || bkState == 2) {
    int gy = bkGhostY();
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (bkCell(bkPiece, bkRot, r, c)) {
      int row = gy + r, col = bkX + c;
      if (row >= 0 && row < BK_H && !want[row][col]) want[row][col] = 8 + bkPiece;
    }
    for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (bkCell(bkPiece, bkRot, r, c)) {
      int row = bkY + r, col = bkX + c;
      if (row >= 0 && row < BK_H) want[row][col] = 1 + bkPiece;
    }
  }
  int S = bkS(), FX = bkFX(), FY = bkFY();
  uint16_t bg = rgb(10, 13, 20), grid = rgb(20, 25, 35);
  for (int r = 0; r < BK_H; r++) for (int c = 0; c < BK_W; c++) {
    uint8_t v = want[r][c];
    if (bkShown[r][c] == v) continue;
    bkShown[r][c] = v;
    int x = FX + c * S, y = FY + r * S;
    if (v >= 1 && v <= 7) { bkBlock(x, y, S, bkColor(v - 1)); continue; }
    tft.fillRect(x, y, S, S, bg);
    if (r) tft.drawFastHLine(x, y, S, grid);
    if (c) tft.drawFastVLine(x, y, S, grid);
    if (v >= 8) tft.drawRect(x + 1, y + 1, S - 2, S - 2, bkColor(v - 8));
  }
}
static void bkDrawNext() {
  int x, y, w, h, s;
  if (gPortrait) { x = 184; y = 4; w = 52; h = 62; s = 8; } else { x = 228; y = 6; w = 86; h = 70; s = 12; }
  tft.fillRoundRect(x, y, w, h, 10, C_CARD);
  ui::textCenter(tft, x + 2, y + 2, w - 4, F_SMALL, TR("التالي", "Next"), C_MUTED, C_CARD);
  // centre the piece in its 4x4 box
  int minc = 4, maxc = -1, minr = 4, maxr = -1;
  for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (bkCell(bkNext, 0, r, c)) { if (c < minc) minc = c; if (c > maxc) maxc = c; if (r < minr) minr = r; if (r > maxr) maxr = r; }
  int pw = (maxc - minc + 1) * s, ph = (maxr - minr + 1) * s;
  int ox = x + (w - pw) / 2, oy = y + 26 + (h - 26 - ph) / 2;
  for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (bkCell(bkNext, 0, r, c)) bkBlock(ox + (c - minc) * s, oy + (r - minr) * s, s, bkColor(bkNext));
}
static void bkDrawStats() {
  char b[24];
  if (gPortrait) {
    tft.fillRoundRect(184, 72, 52, 56, 10, C_CARD);
    ui::textCenter(tft, 186, 74, 48, F_SMALL, TR("النقاط", "Score"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%u", (unsigned)bkScore); drawLatin(210, 112, b, C_YELLOW, C_CARD, middle_center);
    tft.fillRoundRect(4, 4, 52, 62, 10, C_CARD);
    ui::textCenter(tft, 6, 4, 48, F_SMALL, TR("مستوى", "Level"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%d", bkLevel); drawLatin(30, 46, b, C_FG, C_CARD, middle_center, &fonts::Font4);
    tft.fillRoundRect(184, 134, 52, 56, 10, C_CARD);
    ui::textCenter(tft, 186, 136, 48, F_SMALL, TR("صفوف", "Lines"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%u", (unsigned)bkLines); drawLatin(210, 174, b, C_FG, C_CARD, middle_center);
  } else {
    tft.fillRoundRect(228, 82, 86, 64, 10, C_CARD);
    ui::textCenter(tft, 230, 84, 82, F_SMALL, TR("النقاط", "Score"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%u", (unsigned)bkScore); drawLatin(271, 122, b, C_YELLOW, C_CARD, middle_center, &fonts::Font4);
    tft.fillRoundRect(6, 6, 92, 62, 10, C_CARD);
    snprintf(b, sizeof(b), TR("المستوى %d", "Level %d"), bkLevel); ui::textCenter(tft, 8, 8, 88, F_SMALL, b, C_FG, C_CARD);
    snprintf(b, sizeof(b), TR("صفوف %u", "Lines %u"), (unsigned)bkLines); ui::textCenter(tft, 8, 36, 88, F_SMALL, b, C_MUTED, C_CARD);
  }
}
static void bkSpawn() {
  bkPiece = bkNext; bkNext = rnd(7); bkRot = 0; bkX = 3; bkY = bkPiece == 0 ? -1 : 0;
  bkFallAt = millis() + bkInterval();
  if (!bkFits(bkPiece, bkRot, bkX, bkY)) {
    bkState = 3;
    bkNewBest = bkScore > gSet.hiBlocks;
    if (bkNewBest) { gSet.hiBlocks = bkScore; saveScores(); }
  }
}
static void bkReset() {
  memset(bkBoard, 0, sizeof(bkBoard));
  bkScore = 0; bkLines = 0; bkLevel = 1; bkNewBest = false;
  bkNext = rnd(7); bkSpawn();
  bkState = 1;
}
static void drawBlocks() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  int S = bkS(), FX = bkFX(), FY = bkFY();
  tft.fillRoundRect(FX - 4, FY - 4, BK_W * S + 8, BK_H * S + 8, 6, C_CARD);
  memset(bkShown, 0xFF, sizeof(bkShown));
  bkDrawField();
  bkDrawNext();
  bkDrawStats();
  if (gPortrait) {
    tft.fillRoundRect(4, 72, 52, 56, 10, C_CARD);
    tft.fillRect(20, 86, 7, 28, C_FG); tft.fillRect(33, 86, 7, 28, C_FG);
    addBtn(4, 72, 52, 56, G_PAUSE);
    int bw = 58;
    ctrlBtn(2, 250, bw - 4, 66, 0, BK_LEFT); ctrlBtn(2 + bw, 250, bw - 4, 66, 1, BK_RIGHT);
    ctrlBtn(2 + 2 * bw, 250, bw - 4, 66, 2, BK_ROT); ctrlBtn(2 + 3 * bw, 250, bw - 4, 66, 3, BK_DROP);
  } else {
    tft.fillRoundRect(6, 74, 92, 72, 10, C_CARD);
    ui::textCenter(tft, 8, 78, 88, F_SMALL, TR("إيقاف مؤقت", "Paused"), C_FG, C_CARD);
    tft.fillRect(40, 108, 8, 26, C_FG); tft.fillRect(56, 108, 8, 26, C_FG);
    addBtn(6, 74, 92, 72, G_PAUSE);
    ctrlBtn(6, 152, 44, 82, 0, BK_LEFT); ctrlBtn(54, 152, 44, 82, 1, BK_RIGHT);
    ctrlBtn(228, 152, 41, 82, 2, BK_ROT); ctrlBtn(273, 152, 41, 82, 3, BK_DROP);
  }
  // a tap on the field turns the piece too
  addBtn(FX, FY, BK_W * S, BK_H * S, BK_ROT);
  char sub[64];
  if (bkState == 2) {
    snprintf(sub, sizeof(sub), TR("النقاط %u", "Score %u"), (unsigned)bkScore);
    gameOverlay(TR("إيقاف مؤقت", "Paused"), sub, TR("متابعة", "Resume"), TR("جديدة", "New"), TR("خروج", "Exit"));
  } else if (bkState == 3) {
    bestText(sub, sizeof(sub), bkScore, gSet.hiBlocks, bkNewBest);
    gameOverlay(TR("انتهت اللعبة", "Game over"), sub, TR("مرة أخرى", "Again"), TR("خروج", "Exit"), nullptr);
  }
}
static void blocksStart() {
  if (bkState == 0 || bkState == 3) bkReset();
  else if (bkState == 1) bkState = 2;      // came back to a game left running: show it paused
  go(S_BLOCKS);
}
static void blocksPause() { if (bkState == 1) bkState = 2; }

static void bkLock() {
  for (int r = 0; r < 4; r++) for (int c = 0; c < 4; c++) if (bkCell(bkPiece, bkRot, r, c)) {
    int row = bkY + r, col = bkX + c;
    if (row < 0) { bkState = 3; bkNewBest = bkScore > gSet.hiBlocks; if (bkNewBest) { gSet.hiBlocks = bkScore; saveScores(); } drawBlocks(); return; }
    bkBoard[row][col] = 1 + bkPiece;
  }
  int cleared = 0;
  for (int r = BK_H - 1; r >= 0; r--) {
    bool full = true;
    for (int c = 0; c < BK_W; c++) if (!bkBoard[r][c]) { full = false; break; }
    if (!full) continue;
    cleared++;
    for (int rr = r; rr > 0; rr--) memcpy(bkBoard[rr], bkBoard[rr - 1], BK_W);
    memset(bkBoard[0], 0, BK_W);
    r++;                                    // check the same row again
  }
  if (cleared) {
    static const uint16_t PTS[5] = { 0, 100, 300, 500, 800 };
    bkScore += PTS[cleared] * bkLevel;
    bkLines += cleared;
    bkLevel = 1 + bkLines / 10;
  }
  bkSpawn();
  if (bkState == 3) { drawBlocks(); return; }
  bkDrawField(); bkDrawNext();
  if (cleared) bkDrawStats();
}
static void bkMove(int dx) { if (bkFits(bkPiece, bkRot, bkX + dx, bkY)) { bkX += dx; bkDrawField(); } }
static void bkRotate() {
  static const int KICK[5] = { 0, -1, 1, -2, 2 };
  for (int k : KICK) if (bkFits(bkPiece, bkRot + 1, bkX + k, bkY)) { bkRot = (bkRot + 1) & 3; bkX += k; bkDrawField(); return; }
}
static void bkHardDrop() {
  int gy = bkGhostY();
  bkScore += 2 * (gy - bkY);
  bkY = gy;
  bkLock();
  if (bkState == 1) bkDrawStats();
}
static bool blocksTouchDown(int x, int y) {
  int b = hitBtn(x, y);
  if (bkState == 2) {
    if (b == OV_A) { bkState = 1; bkFallAt = millis() + bkInterval(); drawBlocks(); }
    else if (b == OV_B) { bkReset(); drawBlocks(); }
    else if (b == OV_C) go(S_GAMES);
    return true;
  }
  if (bkState == 3) {
    if (b == OV_A) { bkReset(); drawBlocks(); }
    else if (b == OV_B) { bkState = 0; go(S_GAMES); }
    return true;
  }
  switch (b) {
    case G_PAUSE: bkState = 2; drawBlocks(); break;
    case BK_LEFT: bkMove(-1); bkHeld = -1; bkHoldAt = millis() + 220; break;
    case BK_RIGHT: bkMove(1); bkHeld = 1; bkHoldAt = millis() + 220; break;
    case BK_ROT: bkRotate(); break;
    case BK_DROP: bkHardDrop(); break;
  }
  return true;
}
static void tapBlocks(int) {}
static void blocksTick() {
  if (bkState != 1) return;
  uint32_t now = millis();
  if (bkHeld && !gDown) bkHeld = 0;
  if (bkHeld && (int32_t)(now - bkHoldAt) >= 0) { bkMove(bkHeld); bkHoldAt = now + 70; }
  if ((int32_t)(now - bkFallAt) >= 0) {
    bkFallAt = now + bkInterval();
    if (bkFits(bkPiece, bkRot, bkX, bkY + 1)) { bkY++; bkDrawField(); }
    else bkLock();
  }
}

// ======================================================================= GEMS (match three)
static const int GM_N = 7, GM_S = 32, GM_KINDS = 6;
static uint8_t gmBoard[GM_N][GM_N];
static bool gmMark[GM_N][GM_N];
static int gmSel = -1, gmA = -1, gmB = -1, gmCombo = 0, gmLevel = 1;
static uint32_t gmScore = 0, gmGoal = 1500, gmPhaseAt = 0;
static int gmMoves = 20;
static uint8_t gmPhase = 0;    // 0 idle, 1 swapped, 2 showing matches, 3 fallen, 5 level done, 6 game over, 7 paused
static bool gmNewBest = false, gmStarted = false;
static int gmGX() { return gPortrait ? 8 : 90; }
static int gmGY() { return gPortrait ? 44 : 8; }

static void gemShape(int cx, int cy, int t, int r) {
  static const uint8_t C[6][3] = { {240, 70, 90}, {60, 200, 120}, {70, 140, 250}, {250, 200, 40}, {190, 90, 240}, {250, 140, 40} };
  uint16_t c = rgb(C[t][0], C[t][1], C[t][2]), hi = shade(c, 8), lo = shade(c, -6);
  switch (t) {
    case 0: tft.fillCircle(cx, cy, r, lo); tft.fillCircle(cx - 1, cy - 1, r - 2, c); tft.fillCircle(cx - r / 3, cy - r / 3, r / 3, hi); break;
    case 1: tft.fillTriangle(cx, cy - r, cx + r, cy, cx, cy + r, lo); tft.fillTriangle(cx, cy - r, cx - r, cy, cx, cy + r, c);
            tft.fillTriangle(cx, cy - r, cx - r / 2, cy - r / 2 + 2, cx, cy, hi); break;
    case 2: tft.fillRoundRect(cx - r + 1, cy - r + 1, 2 * r - 2, 2 * r - 2, 4, lo); tft.fillRoundRect(cx - r + 1, cy - r + 1, 2 * r - 4, 2 * r - 4, 4, c);
            tft.fillRect(cx - r + 4, cy - r + 4, r / 2, r / 2, hi); break;
    case 3: {
      int px[10], py[10];
      for (int i = 0; i < 10; i++) { float a = -M_PI / 2 + i * M_PI / 5; float rr = (i % 2) ? r * 0.45f : r; px[i] = cx + (int)(rr * cosf(a)); py[i] = cy + (int)(rr * sinf(a)); }
      for (int i = 0; i < 10; i++) tft.fillTriangle(cx, cy, px[i], py[i], px[(i + 1) % 10], py[(i + 1) % 10], i < 5 ? c : lo);
      tft.fillCircle(cx - 2, cy - 2, 2, hi); break;
    }
    case 4: tft.fillTriangle(cx, cy - r, cx + r, cy + r - 2, cx - r, cy + r - 2, lo); tft.fillTriangle(cx, cy - r + 3, cx + r - 4, cy + r - 4, cx - r + 3, cy + r - 4, c);
            tft.fillTriangle(cx, cy - r + 6, cx - 3, cy, cx - r / 2, cy + r / 2 - 2, hi); break;
    case 5: {
      int px[6], py[6];
      for (int i = 0; i < 6; i++) { float a = i * M_PI / 3; px[i] = cx + (int)(r * cosf(a)); py[i] = cy + (int)(r * sinf(a)); }
      for (int i = 0; i < 6; i++) tft.fillTriangle(cx, cy, px[i], py[i], px[(i + 1) % 6], py[(i + 1) % 6], i < 3 ? lo : c);
      tft.fillCircle(cx - 3, cy - 3, 3, hi); break;
    }
  }
}
static void gmCell(int r, int c) {
  int x = gmGX() + c * GM_S, y = gmGY() + r * GM_S;
  uint16_t cell = ((r + c) & 1) ? rgb(34, 44, 60) : rgb(28, 36, 50);
  tft.fillRect(x, y, GM_S, GM_S, C_CARD);
  tft.fillRoundRect(x + 1, y + 1, GM_S - 2, GM_S - 2, 6, cell);
  if (gmSel == r * GM_N + c) { tft.drawRoundRect(x + 1, y + 1, GM_S - 2, GM_S - 2, 6, C_WHITE); tft.drawRoundRect(x + 2, y + 2, GM_S - 4, GM_S - 4, 5, C_WHITE); }
  if (gmBoard[r][c] < GM_KINDS) gemShape(x + GM_S / 2, y + GM_S / 2, gmBoard[r][c], 11);
  if (gmMark[r][c]) { tft.drawCircle(x + GM_S / 2, y + GM_S / 2, 14, C_YELLOW); tft.drawCircle(x + GM_S / 2, y + GM_S / 2, 13, C_YELLOW); }
}
static void gmDrawBoard() { for (int r = 0; r < GM_N; r++) for (int c = 0; c < GM_N; c++) gmCell(r, c); }

static int gmFindMatches() {      // marks cells in runs of 3 or more, returns how many
  memset(gmMark, 0, sizeof(gmMark));
  int n = 0;
  for (int r = 0; r < GM_N; r++) for (int c = 0; c < GM_N; c++) {
    uint8_t t = gmBoard[r][c];
    if (t >= GM_KINDS) continue;
    if (c <= GM_N - 3 && gmBoard[r][c + 1] == t && gmBoard[r][c + 2] == t) {
      for (int k = c; k < GM_N && gmBoard[r][k] == t; k++) gmMark[r][k] = true;
    }
    if (r <= GM_N - 3 && gmBoard[r + 1][c] == t && gmBoard[r + 2][c] == t) {
      for (int k = r; k < GM_N && gmBoard[k][c] == t; k++) gmMark[k][c] = true;
    }
  }
  for (int r = 0; r < GM_N; r++) for (int c = 0; c < GM_N; c++) if (gmMark[r][c]) n++;
  return n;
}
static bool gmRunAt(int r, int c) {
  uint8_t t = gmBoard[r][c];
  int h = 1; for (int k = c - 1; k >= 0 && gmBoard[r][k] == t; k--) h++; for (int k = c + 1; k < GM_N && gmBoard[r][k] == t; k++) h++;
  int v = 1; for (int k = r - 1; k >= 0 && gmBoard[k][c] == t; k--) v++; for (int k = r + 1; k < GM_N && gmBoard[k][c] == t; k++) v++;
  return h >= 3 || v >= 3;
}
static void gmSwap(int a, int b) { uint8_t t = gmBoard[a / GM_N][a % GM_N]; gmBoard[a / GM_N][a % GM_N] = gmBoard[b / GM_N][b % GM_N]; gmBoard[b / GM_N][b % GM_N] = t; }
static bool gmHasMove() {
  for (int r = 0; r < GM_N; r++) for (int c = 0; c < GM_N; c++) {
    int a = r * GM_N + c;
    if (c + 1 < GM_N) { gmSwap(a, a + 1); bool ok = gmRunAt(r, c) || gmRunAt(r, c + 1); gmSwap(a, a + 1); if (ok) return true; }
    if (r + 1 < GM_N) { gmSwap(a, a + GM_N); bool ok = gmRunAt(r, c) || gmRunAt(r + 1, c); gmSwap(a, a + GM_N); if (ok) return true; }
  }
  return false;
}
static void gmFill() {           // a fresh board with no ready matches and at least one move
  do {
    for (int r = 0; r < GM_N; r++) for (int c = 0; c < GM_N; c++) {
      uint8_t t;
      do { t = rnd(GM_KINDS); } while ((c >= 2 && gmBoard[r][c - 1] == t && gmBoard[r][c - 2] == t) || (r >= 2 && gmBoard[r - 1][c] == t && gmBoard[r - 2][c] == t));
      gmBoard[r][c] = t;
    }
  } while (!gmHasMove());
  memset(gmMark, 0, sizeof(gmMark));
}
static void gmNewGame() {
  gmScore = 0; gmLevel = 1; gmGoal = 1500; gmMoves = 20; gmSel = -1; gmPhase = 0; gmNewBest = false; gmStarted = true;
  gmFill();
}
static void gmDrawStats() {
  char b[16];
  if (gPortrait) {
    tft.fillRoundRect(70, 2, 82, 38, 8, C_CARD);
    ui::textCenter(tft, 72, 0, 78, F_SMALL, TR("النقاط", "Score"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%u", (unsigned)gmScore); drawLatin(111, 29, b, C_YELLOW, C_CARD, middle_center);
    tft.fillRoundRect(156, 2, 82, 38, 8, C_CARD);
    ui::textCenter(tft, 158, 0, 78, F_SMALL, TR("الحركات", "Moves"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%d", gmMoves); drawLatin(197, 29, b, C_FG, C_CARD, middle_center);
    tft.fillRoundRect(4, 274, 232, 42, 10, C_CARD);
    char g[48]; snprintf(g, sizeof(g), TR("الهدف %u - المستوى %d", "Goal %u - level %d"), (unsigned)gmGoal, gmLevel);
    ui::textCenter(tft, 8, 274, 224, F_SMALL, g, C_MUTED, C_CARD);
    uint32_t p = gmScore >= gmGoal ? 200 : gmScore * 200 / gmGoal;
    tft.fillRoundRect(20, 300, 200, 8, 4, C_CARD2); if (p) tft.fillRoundRect(20, 300, p, 8, 4, C_GREEN);
  } else {
    tft.fillRoundRect(4, 8, 78, 62, 10, C_CARD);
    ui::textCenter(tft, 6, 8, 74, F_SMALL, TR("النقاط", "Score"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%u", (unsigned)gmScore); drawLatin(43, 50, b, C_YELLOW, C_CARD, middle_center, gmScore > 99999 ? &fonts::Font2 : &fonts::Font4);
    tft.fillRoundRect(4, 74, 78, 62, 10, C_CARD);
    ui::textCenter(tft, 6, 74, 74, F_SMALL, TR("الحركات", "Moves"), C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%d", gmMoves); drawLatin(43, 116, b, C_FG, C_CARD, middle_center, &fonts::Font4);
    tft.fillRoundRect(4, 140, 78, 56, 10, C_CARD);
    char g[24]; snprintf(g, sizeof(g), TR("الهدف %d", "Goal %d"), gmLevel);
    ui::textCenter(tft, 6, 140, 74, F_SMALL, g, C_MUTED, C_CARD);
    snprintf(b, sizeof(b), "%u", (unsigned)gmGoal); drawLatin(43, 172, b, C_FG, C_CARD, middle_center);
    uint32_t p = gmScore >= gmGoal ? 66 : gmScore * 66 / gmGoal;
    tft.fillRoundRect(10, 184, 66, 7, 3, C_CARD2); if (p) tft.fillRoundRect(10, 184, p, 7, 3, C_GREEN);
  }
}
static void drawGems() {
  gBtnN = 0;
  tft.fillScreen(C_BG);
  int GX = gmGX(), GY = gmGY();
  tft.fillRoundRect(GX - 4, GY - 4, GM_N * GM_S + 8, GM_N * GM_S + 8, 10, C_CARD);
  gmDrawBoard();
  gmDrawStats();
  addBtn(GX, GY, GM_N * GM_S, GM_N * GM_S, GEM_BOARD);
  if (gPortrait) button(2, 2, 64, 38, TR("رجوع", "Back"), C_CARD2, C_FG, G_PAUSE);
  else button(4, 200, 78, 36, TR("رجوع", "Back"), C_CARD2, C_FG, G_PAUSE);
  char sub[64];
  if (gmPhase == 7) { snprintf(sub, sizeof(sub), TR("النقاط %u", "Score %u"), (unsigned)gmScore); gameOverlay(TR("إيقاف مؤقت", "Paused"), sub, TR("متابعة", "Resume"), TR("جديدة", "New"), TR("خروج", "Exit")); }
  else if (gmPhase == 5) { snprintf(sub, sizeof(sub), TR("الهدف التالي %u في 20 حركة", "Next goal %u in 20 moves"), (unsigned)gmGoal); gameOverlay(TR("أحسنت! مستوى جديد", "Well done! New level"), sub, TR("تابع", "Go on"), TR("خروج", "Exit"), nullptr); }
  else if (gmPhase == 6) { bestText(sub, sizeof(sub), gmScore, gSet.hiGems, gmNewBest); gameOverlay(TR("انتهت الحركات", "No moves left"), sub, TR("مرة أخرى", "Again"), TR("خروج", "Exit"), nullptr); }
}
static void gemsOpen() {
  if (!gmStarted || gmPhase == 6) gmNewGame();
  else if (gmPhase >= 1 && gmPhase <= 3) { gmFindMatches(); }   // finish any cascade on the next tick
  go(S_GEMS);
}
static void gmEndTurn() {            // board settled: level / game over / reshuffle
  if (gmScore >= gmGoal) {
    gmLevel++; gmGoal += 1500 + gmLevel * 500; gmMoves = 20; gmPhase = 5;
    drawGems(); return;
  }
  if (gmMoves <= 0) {
    gmPhase = 6; gmNewBest = gmScore > gSet.hiGems;
    if (gmNewBest) { gSet.hiGems = gmScore; saveScores(); }
    drawGems(); return;
  }
  gmPhase = 0;
  if (!gmHasMove()) { gmFill(); gmDrawBoard(); toast(TR("لا توجد حركات - خلط جديد", "No moves - shuffled"), C_YELLOW); }
}
static void gmCollapse() {
  int n = 0;
  for (int r = 0; r < GM_N; r++) for (int c = 0; c < GM_N; c++) if (gmMark[r][c]) { gmBoard[r][c] = 0xFF; n++; }
  gmScore += (uint32_t)n * 10 * gmCombo + (n > 3 ? (n - 3) * 20 : 0);
  for (int c = 0; c < GM_N; c++) {
    int w = GM_N - 1;
    for (int r = GM_N - 1; r >= 0; r--) if (gmBoard[r][c] != 0xFF) { uint8_t t = gmBoard[r][c]; gmBoard[r][c] = 0xFF; gmBoard[w--][c] = t; }
    while (w >= 0) gmBoard[w--][c] = rnd(GM_KINDS);
  }
  memset(gmMark, 0, sizeof(gmMark));
}
static void gemsTick() {
  if (gmPhase < 1 || gmPhase > 3) return;
  uint32_t now = millis();
  if (gmPhase == 1 && now - gmPhaseAt >= 160) {
    int a = gmA, b = gmB;
    if (gmFindMatches() == 0) {               // no match: swap back, no move used
      gmSwap(a, b); gmPhase = 0;
      gmCell(a / GM_N, a % GM_N); gmCell(b / GM_N, b % GM_N);
      return;
    }
    gmMoves--; gmCombo = 1;
    gmDrawBoard(); gmDrawStats();
    gmPhase = 2; gmPhaseAt = now;
  } else if (gmPhase == 2 && now - gmPhaseAt >= 260) {
    gmCollapse();
    gmDrawBoard(); gmDrawStats();
    gmPhase = 3; gmPhaseAt = now;
  } else if (gmPhase == 3 && now - gmPhaseAt >= 200) {
    if (gmFindMatches()) { gmCombo++; gmDrawBoard(); gmPhase = 2; gmPhaseAt = now; }
    else gmEndTurn();
  }
}
static void tapGems(int b, int x, int y) {
  if (gmPhase == 7) {
    if (b == OV_A) { gmPhase = 0; drawGems(); }
    else if (b == OV_B) { gmNewGame(); drawGems(); }
    else if (b == OV_C) { gmPhase = 0; go(S_GAMES); }
    return;
  }
  if (gmPhase == 5) { if (b == OV_A) { gmPhase = 0; drawGems(); } else if (b == OV_B) { gmPhase = 0; go(S_GAMES); } return; }
  if (gmPhase == 6) { if (b == OV_A) { gmNewGame(); drawGems(); } else if (b == OV_B) go(S_GAMES); return; }
  if (b == G_PAUSE) { if (gmPhase == 0) { gmSel = -1; gmPhase = 7; drawGems(); } return; }
  if (b != GEM_BOARD || gmPhase != 0) return;
  int c = (x - gmGX()) / GM_S, r = (y - gmGY()) / GM_S;
  if (r < 0 || r >= GM_N || c < 0 || c >= GM_N) return;
  int i = r * GM_N + c;
  if (gmSel < 0) { gmSel = i; gmCell(r, c); return; }
  int s = gmSel; gmSel = -1;
  gmCell(s / GM_N, s % GM_N);
  int sr = s / GM_N, sc = s % GM_N;
  if (abs(sr - r) + abs(sc - c) != 1) {     // not a neighbour: select the new one instead
    if (i != s) { gmSel = i; gmCell(r, c); }
    return;
  }
  gmSwap(s, i); gmA = s; gmB = i;
  gmCell(sr, sc); gmCell(r, c);
  gmPhase = 1; gmPhaseAt = millis();
}

// ======================================================================= RACE (top-down, three lanes)
static LGFX_Sprite* rcSpr = nullptr;
static uint8_t rcState = 0;          // 0 none, 1 running, 2 paused, 3 crashed
static int rcLane = 1;
static float rcX = 0, rcScroll = 0, rcSpeed = 160, rcDist = 0, rcGap = 0, rcSince = 0;
static uint32_t rcLast = 0, rcHudAt = 0;
static bool rcNewBest = false;
struct RcCar { bool on; uint8_t lane, color; float y; };
static RcCar rcCars[5];
static const int RC_BAND = 40;
static int rcRX() { return gPortrait ? 45 : 90; }
static int rcRW() { return gPortrait ? 150 : 140; }
static int rcRY() { return gPortrait ? 40 : 0; }
static int rcPY() { return SH - rcRY() - 30; }              // player centre, road coordinates
static float rcLaneX(int l) { return rcRW() * (2 * l + 1) / 6.0f; }

static void raceFree() { if (rcSpr) { rcSpr->deleteSprite(); delete rcSpr; rcSpr = nullptr; } }

template <class G> static void rcCar(G& g, int cx, int cy, uint16_t body, bool player) {
  const int w = 26, h = 44;
  g.fillRoundRect(cx - w / 2 - 3, cy - h / 2 + 6, 4, 10, 2, C_BLACK); g.fillRoundRect(cx + w / 2 - 1, cy - h / 2 + 6, 4, 10, 2, C_BLACK);
  g.fillRoundRect(cx - w / 2 - 3, cy + h / 2 - 16, 4, 10, 2, C_BLACK); g.fillRoundRect(cx + w / 2 - 1, cy + h / 2 - 16, 4, 10, 2, C_BLACK);
  g.fillRoundRect(cx - w / 2, cy - h / 2, w, h, 8, body);
  g.fillRoundRect(cx - w / 2 + 4, cy - h / 2 + (player ? 9 : 25), w - 8, 9, 3, rgb(150, 210, 250));
  g.fillRoundRect(cx - w / 2 + 5, cy - h / 2 + (player ? 26 : 10), w - 10, 7, 3, rgb(90, 140, 180));
  if (player) { g.fillRect(cx - 2, cy - h / 2 + 2, 4, h - 4, shade(body, 6)); g.fillCircle(cx - 8, cy - h / 2 + 3, 2, C_YELLOW); g.fillCircle(cx + 8, cy - h / 2 + 3, 2, C_YELLOW); }
  else { g.fillCircle(cx - 8, cy + h / 2 - 3, 2, C_RED); g.fillCircle(cx + 8, cy + h / 2 - 3, 2, C_RED); }
}
static uint16_t rcCarColor(uint8_t i) {
  static const uint8_t P[5][3] = { {70, 120, 250}, {250, 200, 40}, {60, 200, 120}, {190, 90, 240}, {240, 240, 240} };
  return rgb(P[i % 5][0], P[i % 5][1], P[i % 5][2]);
}
static void rcRenderRoad() {
  int RW = rcRW(), RX = rcRX(), RY = rcRY(), RH = SH - RY, W = RW + 12;
  if (!rcSpr) {
    rcSpr = new LGFX_Sprite(&tft);
    rcSpr->setColorDepth(16);
    if (!rcSpr->createSprite(W, RC_BAND)) { delete rcSpr; rcSpr = nullptr; return; }
  }
  uint16_t road = rgb(60, 64, 72), dash = rgb(230, 230, 230);
  int sc = (int)rcScroll;
  int py = rcPY();
  for (int by = 0; by < RH; by += RC_BAND) {
    LGFX_Sprite& s = *rcSpr;
    s.fillSprite(road);
    for (int y = 0; y < RC_BAND; y++) {
      int wy = by + y - sc;                      // road coordinate that scrolls down
      bool red = ((wy % 16) + 16) % 16 < 8;
      s.drawFastHLine(0, y, 6, red ? C_RED : C_WHITE);
      s.drawFastHLine(RW + 6, y, 6, red ? C_WHITE : C_RED);
      if ((((wy % 36) + 36) % 36) < 18) for (int l = 1; l < 3; l++) s.drawFastHLine(6 + l * RW / 3 - 2, y, 4, dash);
    }
    for (auto& e : rcCars) if (e.on && e.y + 26 > by && e.y - 26 < by + RC_BAND)
      rcCar(s, 6 + (int)rcLaneX(e.lane), (int)e.y - by, rcCarColor(e.color), false);
    if (py + 26 > by && py - 26 < by + RC_BAND) rcCar(s, 6 + (int)rcX, py - by, rgb(240, 60, 80), true);
    s.pushSprite(RX - 6, RY + by);
  }
}
static void rcDrawHud() {
  char d[16], v[16];
  snprintf(d, sizeof(d), "%u.%02u km", (unsigned)((uint32_t)rcDist / 1000), (unsigned)(((uint32_t)rcDist % 1000) / 10));
  snprintf(v, sizeof(v), "%d", (int)(rcSpeed * 0.45f));
  if (gPortrait) {
    drawLatin(46, 28, d, C_FG, C_CARD, middle_center);
    drawLatin(SW - 46, 28, v, C_YELLOW, C_CARD, middle_center);
  } else {
    tft.fillRect(8, 28, 70, 18, C_CARD); drawLatin(43, 36, d, C_FG, C_CARD, middle_center);
    tft.fillRect(SW - 78, 28, 70, 18, C_CARD); drawLatin(SW - 43, 36, v, C_YELLOW, C_CARD, middle_center);
  }
}
static void drawRace() {
  gBtnN = 0;
  uint16_t grass = rgb(40, 110, 60), grass2 = rgb(34, 98, 52), tree = rgb(30, 80, 40), leaf = rgb(60, 140, 70);
  tft.fillScreen(grass);
  for (int y = 0; y < SH; y += 20) tft.fillRect(0, y, SW, 10, grass2);
  int RX = rcRX(), RW = rcRW();
  int lw = RX - 6, rx0 = RX + RW + 6;
  for (int i = 0; i < 5; i++) {
    int ty = 70 + i * 56;
    if (ty > SH - 20) break;
    if (lw > 30) { tft.fillCircle(lw / 2, ty, 12, tree); tft.fillCircle(lw / 2 - 4, ty - 4, 5, leaf); }
    if (SW - rx0 > 30) { tft.fillCircle((rx0 + SW) / 2, ty + 28, 12, tree); tft.fillCircle((rx0 + SW) / 2 - 4, ty + 24, 5, leaf); }
  }
  if (gPortrait) {
    tft.fillRect(0, 0, SW, 40, C_BG);
    tft.fillRoundRect(2, 2, 88, 36, 8, C_CARD); ui::textCenter(tft, 4, 0, 84, F_SMALL, TR("المسافة", "Distance"), C_MUTED, C_CARD);
    tft.fillRoundRect(SW - 90, 2, 88, 36, 8, C_CARD); ui::textCenter(tft, SW - 88, 0, 84, F_SMALL, TR("السرعة", "Speed"), C_MUTED, C_CARD);
    ctrlBtn(SW / 2 - 24, 2, 48, 36, 4, G_PAUSE);
    // arrows on the grass
    tft.fillTriangle(30, SH - 52, 30, SH - 24, 8, SH - 38, C_WHITE);
    tft.fillTriangle(SW - 30, SH - 52, SW - 30, SH - 24, SW - 8, SH - 38, C_WHITE);
  } else {
    tft.fillRoundRect(4, 4, 78, 46, 10, C_CARD); ui::textCenter(tft, 6, 4, 74, F_SMALL, TR("المسافة", "Distance"), C_MUTED, C_CARD);
    tft.fillRoundRect(SW - 82, 4, 78, 46, 10, C_CARD); ui::textCenter(tft, SW - 80, 4, 74, F_SMALL, TR("السرعة", "Speed"), C_MUTED, C_CARD);
    ctrlBtn(4, 56, 78, 40, 4, G_PAUSE);
    tft.fillRoundRect(4, 176, 78, 58, 12, C_CARD2); tft.fillTriangle(52, 190, 52, 220, 30, 205, C_FG);
    tft.fillRoundRect(SW - 82, 176, 78, 58, 12, C_CARD2); tft.fillTriangle(SW - 52, 190, SW - 52, 220, SW - 30, 205, C_FG);
  }
  rcDrawHud();
  rcRenderRoad();
  if (!rcSpr) { toast(TR("لا توجد ذاكرة كافية", "Not enough memory"), C_RED); return; }
  char sub[64];
  if (rcState == 2) { snprintf(sub, sizeof(sub), TR("المسافة %u م", "Distance %u m"), (unsigned)rcDist); gameOverlay(TR("إيقاف مؤقت", "Paused"), sub, TR("متابعة", "Resume"), TR("جديدة", "New"), TR("خروج", "Exit")); }
  else if (rcState == 3) {
    if (rcNewBest) snprintf(sub, sizeof(sub), TR("رقم قياسي جديد %u م", "New record %u m"), (unsigned)rcDist);
    else snprintf(sub, sizeof(sub), TR("%u م - الأفضل %u م", "%u m - best %u m"), (unsigned)rcDist, (unsigned)gSet.hiRace);
    gameOverlay(TR("اصطدام!", "Crash!"), sub, TR("مرة أخرى", "Again"), TR("خروج", "Exit"), nullptr);
  }
}
static void rcReset() {
  memset(rcCars, 0, sizeof(rcCars));
  rcLane = 1; rcX = rcLaneX(1); rcScroll = 0; rcSpeed = 160; rcDist = 0; rcGap = 140; rcSince = 0; rcNewBest = false;
  rcState = 1; rcLast = millis();
}
static void raceStart() {
  if (rcState == 0 || rcState == 3) rcReset();
  else if (rcState == 1) rcState = 2;
  rcX = rcLaneX(rcLane);                      // the screen direction may have changed
  go(S_RACE);
}
static void racePause() { if (rcState == 1) rcState = 2; }
static void rcSpawn() {
  int lane = rnd(3);
  // keep a free lane: never two cars side by side near the top unless the third lane is clear there
  for (auto& e : rcCars) if (e.on && e.y < 60 && e.lane == lane) return;
  int slot = -1; for (int i = 0; i < 5; i++) if (!rcCars[i].on) { slot = i; break; }
  if (slot < 0) return;
  rcCars[slot] = { true, (uint8_t)lane, (uint8_t)rnd(5), -26.0f };
  if (rnd(10) < 3) {                          // sometimes a pair, always leaving one lane open
    int l2 = (lane + 1 + rnd(2)) % 3;
    for (int i = 0; i < 5; i++) if (!rcCars[i].on) { rcCars[i] = { true, (uint8_t)l2, (uint8_t)rnd(5), -26.0f }; break; }
  }
}
static void raceTick() {
  if (rcState != 1) return;
  uint32_t now = millis();
  uint32_t ms = now - rcLast;
  if (ms < 25) return;
  if (ms > 100) ms = 100;
  rcLast = now;
  float dt = ms / 1000.0f;
  if (rcSpeed < 520) rcSpeed += 6 * dt;
  rcScroll += rcSpeed * dt;
  if (rcScroll > 1e6f) rcScroll -= 144 * 1000;  // keep the stripe pattern, avoid float drift
  rcDist += rcSpeed * dt / 8;
  float rel = rcSpeed * 0.55f;
  rcSince += rel * dt;
  if (rcSince >= rcGap) { rcSince = 0; rcGap = 90 + rnd(110); rcSpawn(); }
  int RH = SH - rcRY();
  for (auto& e : rcCars) if (e.on) { e.y += rel * dt; if (e.y > RH + 30) e.on = false; }
  float tx = rcLaneX(rcLane), step = 600 * dt;
  if (rcX < tx) rcX = rcX + step > tx ? tx : rcX + step;
  else if (rcX > tx) rcX = rcX - step < tx ? tx : rcX - step;
  int py = rcPY();
  for (auto& e : rcCars) if (e.on && fabsf(rcLaneX(e.lane) - rcX) < 24 && fabsf(e.y - py) < 40) {
    rcState = 3;
    rcNewBest = (uint32_t)rcDist > gSet.hiRace;
    if (rcNewBest) { gSet.hiRace = (uint32_t)rcDist; saveScores(); }
    rcRenderRoad();
    drawRace();
    return;
  }
  rcRenderRoad();
  if (now - rcHudAt > 250) { rcHudAt = now; rcDrawHud(); }
}
static bool raceTouchDown(int x, int y) {
  int b = hitBtn(x, y);
  if (rcState == 2) {
    if (b == OV_A) { rcState = 1; rcLast = millis(); drawRace(); }
    else if (b == OV_B) { rcReset(); drawRace(); }
    else if (b == OV_C) go(S_GAMES);
    return true;
  }
  if (rcState == 3) {
    if (b == OV_A) { rcReset(); drawRace(); }
    else if (b == OV_B) { rcState = 0; go(S_GAMES); }
    return true;
  }
  if (b == G_PAUSE) { rcState = 2; drawRace(); return true; }
  if (x < SW / 2) { if (rcLane > 0) rcLane--; }
  else if (rcLane < 2) rcLane++;
  return true;
}
static void tapRace(int) {}

// ======================================================================= shared entry points
static bool gameTouchDown(int x, int y) {
  if (gScreen == S_BLOCKS) return blocksTouchDown(x, y);
  if (gScreen == S_RACE) return raceTouchDown(x, y);
  return false;
}
static void gamesTick() {
  // a game left by another screen (a message, a call) waits paused
  if (gScreen != S_BLOCKS && bkState == 1) bkState = 2;
  if (gScreen != S_RACE && rcState == 1) rcState = 2;
  if (gPower == P_OFF) return;
  if (gScreen == S_BLOCKS) blocksTick();
  else if (gScreen == S_GEMS) gemsTick();
  else if (gScreen == S_RACE) raceTick();
}
static bool gameRunning() {
  return (gScreen == S_BLOCKS && bkState == 1) || (gScreen == S_RACE && rcState == 1) || (gScreen == S_GEMS && gmPhase >= 1 && gmPhase <= 3);
}
