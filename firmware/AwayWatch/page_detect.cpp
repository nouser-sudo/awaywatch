// The detector's pages (engine: detect.cpp).
//
//   Detect          everything found, newest first, two lines each (a main page).
//                   lower tap: next   hold lower: open its card   upper tap: next main page
//   the alert card  pops up by itself for a new finding, or opens from Detect.
//                   lower tap: next choice   upper tap: do it   hold upper: close
//                   (OK / Snooze 10 min / 1 h / 4 h / Ignore this device)
//   Alert settings  what alerts and how.
//                   lower tap: next row   upper tap: change   hold lower: change back

#include <new>  // std::nothrow
#include "detect.h"
#include "display.h"
#include "settings.h"
#include "scan_ble.h"  // fmtAddr

namespace {

constexpr uint16_t DETECT_COLOR = 0xC0E0;  // amber-red header
constexpr uint16_t SEL_BG = 0x1A5F;

void agoText(char *out, size_t n, uint32_t now, uint32_t then) {
  int32_t d = (int32_t)(now - then);
  if (d < 5000) snprintf(out, n, "now");
  else {
    char t[16];
    fmtDuration(t, sizeof t, d / 1000);
    snprintf(out, n, "%s ago", t);
  }
}

// What to show as its name: hidden in privacy mode.
const char *shownName(const Finding &f) { return settings.privacy || !f.name[0] ? "" : f.name; }

// ---- Detect list -------------------------------------------------------------------

Finding *list = nullptr;
int listCount = 0, sel = 0, top = 0;
uint32_t seenChanges = 0, lastDrawMs = 0;
constexpr int ROWS = 4, ROW_H = 31;

void refreshList() {
  if (!list) list = new (std::nothrow) Finding[DETECT_MAX];
  listCount = list ? detectSnapshot(list, DETECT_MAX, false) : 0;
  if (sel >= listCount) sel = max(0, listCount - 1);
  seenChanges = detectChanges();
}

void drawList(uint32_t now) {
  frame.fillSprite(TFT_BLACK);
  int types[DT_COUNT];
  int near = detectNearby(types);
  char right[32];
  snprintf(right, sizeof right, "%d nearby", near);
  drawHeader("Detect", right, DETECT_COLOR);
  frame.setTextDatum(TL_DATUM);
  if (!listCount) {
    frame.setTextFont(2);
    frame.setTextColor(TFT_GREEN);
    frame.drawString("Nothing found yet.", 8, 30);
    frame.setTextColor(TFT_LIGHTGREY);
    frame.drawString("Listening for trackers, ALPR cameras,", 8, 56);
    frame.drawString("body cams, camera glasses, drones,", 8, 72);
    frame.drawString("skimmer modules and hacking gadgets.", 8, 88);
    frame.setTextColor(TFT_DARKGREY);
    drawClipped(detectWatchText(), 8, 114, SCREEN_W - 16);
    pushFrame();
    return;
  }
  if (sel < top) top = sel;
  if (sel >= top + ROWS) top = sel - ROWS + 1;
  for (int i = 0; i < ROWS && top + i < listCount; i++) {
    const Finding &f = list[top + i];
    int y = 20 + i * ROW_H;
    bool near = (int32_t)(now - f.lastMs) < 120000;
    if (top + i == sel) frame.fillRoundRect(2, y, SCREEN_W - 8, ROW_H - 1, 4, SEL_BG);
    frame.setTextFont(2);
    frame.setTextColor(near ? verdictColor(f.verdict) : TFT_DARKGREY);
    frame.drawString(verdictName(f.verdict), 6, y);
    int x = 6 + frame.textWidth(verdictName(f.verdict)) + 8;
    frame.setTextColor(near ? TFT_WHITE : TFT_LIGHTGREY);
    char line[64];
    const char *nm = shownName(f);
    snprintf(line, sizeof line, nm[0] ? "%s \"%s\"" : "%s", f.what, nm);
    drawClipped(line, x, y, SCREEN_W - x - 10);
    char ago[20];
    agoText(ago, sizeof ago, now, f.lastMs);
    snprintf(line, sizeof line, "%s conf. | %d dBm | %s | %s", confidenceName(f.conf), f.rssi, ago, f.why);
    frame.setTextFont(1);
    frame.setTextColor(TFT_DARKGREY);
    drawClipped(line, 10, y + 17, SCREEN_W - 20);
  }
  frame.fillRect(SCREEN_W - 3, 20, 3, 124, 0x2104);
  int barH = max(8, 124 * min(ROWS, listCount) / listCount);
  int barY = 20 + (listCount > ROWS ? (124 - barH) * top / (listCount - ROWS) : 0);
  frame.fillRect(SCREEN_W - 3, barY, 3, barH, TFT_LIGHTGREY);
  drawHints("next page", "next, hold: details");
  pushFrame();
}

void detectEnter() {
  refreshList();
  lastDrawMs = 0;
  Serial.printf("[screen] Detect: %d found\n", listCount);
}

void detectTick(uint32_t now, const Input &in) {
  bool moved = false;
  if (in.lowerShort && listCount) sel = (sel + 1) % listCount, moved = true;
  if (in.lowerLong && listCount) {
    detectShowCard(list[sel].addr);
    return;
  }
  if (detectChanges() != seenChanges) refreshList(), moved = true;
  if (moved || now - lastDrawMs >= 1000) {
    lastDrawMs = now;
    drawList(now);
  }
}

// ---- the alert card ----------------------------------------------------------------

enum Choice : uint8_t { C_OK, C_SNOOZE10, C_SNOOZE60, C_SNOOZE240, C_IGNORE, C_COUNT };
const char *const CHOICES[] = {"OK", "Snooze 10 min", "Snooze 1 h", "Snooze 4 h", "Ignore forever"};
int choice = 0;
bool confirmIgnore = false;
uint32_t cardDrawMs = 0;

void closeCard() {
  detectCardDone();
  const Page *back = previousPage();
  if (back && back != &alertCardPage && back != &lockPage) openPage(back);
  else goHome();
}

void drawCard(uint32_t now) {
  Finding f;
  frame.fillSprite(TFT_BLACK);
  if (!detectAlertFinding(f)) {
    drawHeader("Alert", "", DETECT_COLOR);
    frame.setTextFont(2);
    frame.setTextColor(TFT_LIGHTGREY);
    frame.drawString("That device is gone from the list.", 8, 40);
    drawHints("close", nullptr);
    pushFrame();
    return;
  }
  uint16_t vc = verdictColor(f.verdict);
  bool hot = f.verdict == V_FOLLOWING || f.conf == CONF_HIGH;
  // A flashing border on a fresh alert, so it catches the eye.
  if (hot && (now / 400) % 2 && now - f.lastMs < 30000) frame.drawRect(0, 0, SCREEN_W, SCREEN_H, vc), frame.drawRect(1, 1, SCREEN_W - 2, SCREEN_H - 2, vc);
  drawHeader(detectTypeName(f.type), verdictName(f.verdict), hot ? TFT_RED : DETECT_COLOR);
  frame.setTextDatum(TL_DATUM);
  frame.setTextFont(4);
  frame.setTextColor(vc);
  drawClipped(f.what, 8, 20, SCREEN_W - 70);
  drawSignalBars(SCREEN_W - 40, 22, f.rssi);
  frame.setTextFont(2);
  char line[80], addr[20], ago[20], since[16];
  int y = 48;
  auto put = [&](uint16_t c) {
    frame.setTextColor(c);
    drawClipped(line, 8, y, SCREEN_W - 16);
    y += 16;
  };
  snprintf(line, sizeof line, "Confidence: %s. Seen by: %s", confidenceName(f.conf), f.why);
  put(f.conf == CONF_HIGH ? TFT_ORANGE : TFT_LIGHTGREY);
  fmtAddr(addr, sizeof addr, f.addr);
  const char *nm = shownName(f);
  snprintf(line, sizeof line, "%s %s%s%s", f.wifi ? "WiFi" : "Bluetooth", addr, nm[0] ? "  " : "", nm);
  put(TFT_LIGHTGREY);
  agoText(ago, sizeof ago, now, f.lastMs);
  fmtDuration(since, sizeof since, (f.lastMs - f.firstMs) / 1000);
  if (f.visits)
    snprintf(line, sizeof line, "%d dBm %s; heard over %s; came back %lu time%s", f.rssi, ago, since,
             (unsigned long)f.visits, f.visits == 1 ? "" : "s");
  else snprintf(line, sizeof line, "%d dBm %s; heard for %s", f.rssi, ago, since);
  put(TFT_LIGHTGREY);
  const char *advice = f.verdict == V_FOLLOWING ? "It is staying with you. Check bags, coat and car."
                       : f.verdict == V_SPAM    ? "Many fakes at once: someone nearby is spoofing."
                       : f.verdict == V_MET_BEFORE ? "You have met this one before, on an earlier day."
                                                   : "First time you meet this one.";
  snprintf(line, sizeof line, "%s", advice);
  put(vc);
  // The choice row.
  int cy = SCREEN_H - 34;
  frame.fillRoundRect(6, cy, SCREEN_W - 12, 18, 4, SEL_BG);
  frame.setTextColor(TFT_WHITE);
  snprintf(line, sizeof line, "< %s >", confirmIgnore ? "Ignore forever: press again" : CHOICES[choice]);
  frame.setTextDatum(TC_DATUM);
  frame.drawString(line, SCREEN_W / 2, cy + 1);
  frame.setTextDatum(TL_DATUM);
  drawHints("do it", "next choice");
  pushFrame();
}

void cardEnter() {
  choice = 0;
  confirmIgnore = false;
  cardDrawMs = 0;
  Finding f;
  if (detectAlertFinding(f)) Serial.printf("[screen] Alert: %s, %s\n", verdictName(f.verdict), f.what);
}

void cardTick(uint32_t now, const Input &in) {
  if (in.upperLong) {
    closeCard();
    return;
  }
  if (in.lowerShort) {
    choice = (choice + 1) % C_COUNT;
    confirmIgnore = false;
    cardDrawMs = 0;
  }
  if (in.upperShort) {
    Finding f;
    bool have = detectAlertFinding(f);
    static const uint32_t SNOOZE[] = {0, 600000, 3600000, 14400000};
    if (!have || choice == C_OK) {
      closeCard();
      return;
    }
    if (choice == C_IGNORE) {
      if (!confirmIgnore) {
        confirmIgnore = true;
        cardDrawMs = 0;
      } else {
        detectIgnore(f.addr);
        Serial.printf("[ui] ignored forever: %s\n", f.what);
        closeCard();
        return;
      }
    } else {
      detectSnooze(f.addr, SNOOZE[choice]);
      Serial.printf("[ui] snoozed %s: %s\n", CHOICES[choice], f.what);
      closeCard();
      return;
    }
  }
  if (now - cardDrawMs >= 200) {
    cardDrawMs = now;
    drawCard(now);
  }
}

// ---- Alert settings ----------------------------------------------------------------

enum Row : uint8_t {
  R_WATCH, R_POPUP, R_LEVEL, R_AUTO, R_SNOOZE_ALL,
  R_TYPE_FIRST, R_TYPE_LAST = R_TYPE_FIRST + DT_COUNT - 1,
  R_IGNORED, R_DONE, R_COUNT
};
int asel = 0, atop = 0;
bool clearConfirm = false;
uint32_t setDrawMs = 0;
constexpr int VISIBLE = 8;
const uint32_t SNOOZE_ALL[] = {0, 600000, 1800000, 3600000, 14400000};
const char *const SNOOZE_ALL_NAMES[] = {"off", "10 min", "30 min", "1 h", "4 h"};

const char *label(int r, char *buf, size_t n) {
  switch (r) {
    case R_WATCH: return "Background watch";
    case R_POPUP: return "Pop-up card";
    case R_LEVEL: return "Alert on";
    case R_AUTO: return "Auto snooze";
    case R_SNOOZE_ALL: return "Snooze all alerts";
    case R_IGNORED: return "Ignored devices";
    case R_DONE: return "Done";
  }
  snprintf(buf, n, "Show: %s", detectTypeName((DetectType)(r - R_TYPE_FIRST)));
  return buf;
}

void value(int r, char *out, size_t n) {
  switch (r) {
    case R_WATCH: snprintf(out, n, settings.bgWatch ? "on" : "off (only open pages)"); return;
    case R_POPUP: snprintf(out, n, settings.alertPopup ? "show" : "log only"); return;
    case R_LEVEL: {
      static const char *L[] = {"everything", "medium + high", "high only"};
      snprintf(out, n, "%s", L[min<uint8_t>(settings.alertLevel, 2)]);
      return;
    }
    case R_AUTO: {
      static const char *A[] = {"never", "after 5 alerts", "after 10"};
      snprintf(out, n, "%s", A[min<uint8_t>(settings.autoSnoozeIdx, 2)]);
      return;
    }
    case R_SNOOZE_ALL: {
      uint32_t left = detectSnoozeAllLeftMs();
      if (!left) snprintf(out, n, "off");
      else {
        char t[16];
        fmtDuration(t, sizeof t, left / 1000);
        snprintf(out, n, "%s left", t);
      }
      return;
    }
    case R_IGNORED:
      if (clearConfirm) snprintf(out, n, "press again: clear");
      else snprintf(out, n, "%d%s", detectIgnoredCount(), detectIgnoredCount() ? ", press: clear" : "");
      return;
    case R_DONE: snprintf(out, n, "back to menu"); return;
  }
  snprintf(out, n, (settings.typeOff >> (r - R_TYPE_FIRST)) & 1 ? "off" : "on");
}

template <typename T>
void step(T &v, int dir, int lo, int hi) {
  int x = (int)v + dir;
  if (x > hi) x = lo;
  if (x < lo) x = hi;
  v = (T)x;
}

void change(int dir) {
  if (asel != R_IGNORED) clearConfirm = false;
  switch (asel) {
    case R_WATCH: settings.bgWatch = !settings.bgWatch; break;
    case R_POPUP: settings.alertPopup = !settings.alertPopup; break;
    case R_LEVEL: step(settings.alertLevel, dir, 0, 2); break;
    case R_AUTO: step(settings.autoSnoozeIdx, dir, 0, 2); break;
    case R_SNOOZE_ALL: {
      // Steps through the choices from whatever is left now.
      uint32_t left = detectSnoozeAllLeftMs();
      int k = 0;
      for (int i = 0; i < 5; i++)
        if (left > SNOOZE_ALL[i] - (i ? 60000 : 0)) k = i;
      if (!left) k = 0;
      step(k, dir, 0, 4);
      detectSnoozeAll(SNOOZE_ALL[k]);
      Serial.printf("[ui] snooze all: %s\n", SNOOZE_ALL_NAMES[k]);
      return;
    }
    case R_IGNORED:
      if (!detectIgnoredCount()) return;
      if (!clearConfirm) clearConfirm = true;
      else {
        detectClearIgnored();
        clearConfirm = false;
        Serial.println("[ui] ignore list cleared");
      }
      return;
    case R_DONE: goMenu(); return;
    default: settings.typeOff ^= 1u << (asel - R_TYPE_FIRST); break;
  }
  settingsSave();
  char b[24], v[32];
  value(asel, v, sizeof v);
  Serial.printf("[settings] %s = %s\n", label(asel, b, sizeof b), v);
}

void drawSettings() {
  frame.fillSprite(TFT_BLACK);
  drawHeader("Alert settings", "hold top: menu", DETECT_COLOR);
  frame.setTextFont(2);
  for (int i = 0; i < VISIBLE && atop + i < R_COUNT; i++) {
    int r = atop + i, y = 20 + i * 16;
    if (r == asel) frame.fillRoundRect(2, y, SCREEN_W - 8, 16, 3, SEL_BG);
    char b[32], v[32];
    frame.setTextColor(r == asel ? TFT_WHITE : TFT_LIGHTGREY);
    frame.setTextDatum(TL_DATUM);
    frame.drawString(label(r, b, sizeof b), 8, y);
    value(r, v, sizeof v);
    frame.setTextColor(r == asel ? TFT_YELLOW : TFT_SKYBLUE);
    frame.setTextDatum(TR_DATUM);
    frame.drawString(v, SCREEN_W - 12, y);
  }
  frame.setTextDatum(TL_DATUM);
  int barH = 128 * VISIBLE / R_COUNT, barY = 20 + (128 - barH) * atop / (R_COUNT - VISIBLE);
  frame.fillRect(SCREEN_W - 3, 20, 3, 128, 0x2104);
  frame.fillRect(SCREEN_W - 3, barY, 3, barH, TFT_LIGHTGREY);
  drawHints("change", "next");
  pushFrame();
}

void setEnter() {
  clearConfirm = false;
  setDrawMs = 0;
  Serial.println("[screen] Alert settings");
}

void setTick(uint32_t now, const Input &in) {
  bool dirty = false;
  if (in.lowerShort) {
    asel = (asel + 1) % R_COUNT;
    if (asel == 0) atop = 0;
    if (asel >= atop + VISIBLE) atop = asel - VISIBLE + 1;
    if (asel != R_IGNORED) clearConfirm = false;
    dirty = true;
  }
  if (in.upperShort) change(+1), dirty = true;
  if (in.lowerLong) change(-1), dirty = true;
  if (dirty || now - setDrawMs >= 1000) {
    setDrawMs = now;
    drawSettings();
  }
}

}  // namespace

const Page detectPage = {"Detect", detectEnter, [] {}, detectTick, PAGE_MAIN};
const Page alertCardPage = {"Alert", cardEnter, [] {}, cardTick, PAGE_OWN_BACK};
const Page alertSetPage = {"Alert settings", setEnter, [] {}, setTick, 0};
