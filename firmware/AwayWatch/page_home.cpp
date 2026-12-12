// Home: AwayWatch's status screen, the first thing you see.
//   big line     ALL CLEAR (green), "n nearby, no alerts" (yellow) or "n ALERTS" (red)
//   cards        lower tap shows the next: Nearby (what kind, how many),
//                Latest (the last Security log lines), Board (battery, watch,
//                snooze, lock, privacy)
//   upper tap    the next main page (Detect)    hold upper: the menu
//   hold lower   lock now (when a PIN is set)

#include <time.h>
#include "detect.h"
#include "display.h"
#include "settings.h"
#include "seclog.h"
#include "tools.h"  // batteryMinutesLeft

namespace {

int card = 0;
constexpr int CARDS = 3;
uint32_t lastDrawMs = 0, seenChanges = 0, seenLog = 0;

void clockText(char *out, size_t n) {
  time_t t = time(nullptr);
  if (t < 1700000000) {
    out[0] = 0;
    return;
  }
  t += tzOffsetSeconds();
  struct tm tm;
  gmtime_r(&t, &tm);
  snprintf(out, n, "%02d:%02d", tm.tm_hour, tm.tm_min);
}

void drawNearby(int y) {
  int types[DT_COUNT];
  detectNearby(types);
  frame.setTextFont(2);
  for (int t = 0; t < DT_COUNT; t++) {
    int col = t % 2, row = t / 2;
    int x = 8 + col * 156, yy = y + row * 17;
    bool off = (settings.typeOff >> t) & 1;
    frame.setTextColor(off ? 0x39E7 : types[t] ? TFT_ORANGE : TFT_DARKGREY);
    frame.setTextDatum(TL_DATUM);
    frame.drawString(detectTypeName((DetectType)t), x, yy);
    char n[8];
    snprintf(n, sizeof n, off ? "off" : "%d", types[t]);
    frame.setTextDatum(TR_DATUM);
    frame.drawString(n, x + 146, yy);
  }
  frame.setTextDatum(TL_DATUM);
}

void drawLatest(int y) {
  frame.setTextFont(2);
  int n = secLogCount();
  if (!n) {
    frame.setTextColor(TFT_DARKGREY);
    frame.drawString("Nothing in the Security log yet.", 8, y);
    return;
  }
  for (int i = 0; i < 4 && i < n; i++) {
    SecLogEntry e;
    if (!secLogGet(i, e)) break;
    char when[24], line[200];
    secLogWhen(e, when, sizeof when);
    snprintf(line, sizeof line, "%s  %s", when, e.text);
    frame.setTextColor(e.mark == 3 ? TFT_RED : e.mark == 2 ? TFT_ORANGE : TFT_LIGHTGREY);
    drawClipped(line, 8, y + i * 17, SCREEN_W - 16);
  }
}

void drawBoard(int y) {
  frame.setTextFont(2);
  frame.setTextColor(TFT_LIGHTGREY);
  char line[64];
  int ln = 0;
  auto put = [&](uint16_t c) {
    frame.setTextColor(c);
    drawClipped(line, 8, y + ln++ * 17, SCREEN_W - 16);
  };
  if (onBattery()) {
    int mv = batteryMillivolts(), left = batteryMinutesLeft();
    if (left >= 0) snprintf(line, sizeof line, "Battery %.2f V, about %dh %02dm left", mv / 1000.0f, left / 60, left % 60);
    else snprintf(line, sizeof line, "Battery %.2f V", mv / 1000.0f);
  } else {
    snprintf(line, sizeof line, "On USB power");
  }
  put(TFT_LIGHTGREY);
  snprintf(line, sizeof line, "Detector: %s", detectWatchText());
  put(detectWatching() ? TFT_GREEN : TFT_LIGHTGREY);
  uint32_t sn = detectSnoozeAllLeftMs();
  if (sn) {
    char t[16];
    fmtDuration(t, sizeof t, sn / 1000);
    snprintf(line, sizeof line, "All alerts snoozed: %s left", t);
    put(TFT_ORANGE);
  }
  snprintf(line, sizeof line, "Lock: %s.  Privacy mode: %s", lockPinSet() ? "PIN set" : "no PIN",
           settings.privacy ? "on" : "off");
  put(TFT_LIGHTGREY);
}

void draw() {
  frame.fillSprite(TFT_BLACK);
  char right[16];
  clockText(right, sizeof right);
  drawHeader("AwayWatch", right, 0x2A69);
  int alerts = detectAlertingNow(), near = detectNearby(nullptr);
  char big[32];
  uint16_t c;
  if (alerts) snprintf(big, sizeof big, "%d ALERT%s", alerts, alerts == 1 ? "" : "S"), c = TFT_RED;
  else if (near) snprintf(big, sizeof big, "%d nearby, no alerts", near), c = TFT_YELLOW;
  else snprintf(big, sizeof big, "ALL CLEAR"), c = TFT_GREEN;
  frame.setTextDatum(TC_DATUM);
  frame.setTextFont(4);
  frame.setTextColor(c);
  frame.drawString(big, SCREEN_W / 2, 22);
  frame.setTextDatum(TL_DATUM);
  static const char *TITLES[] = {"Nearby", "Latest", "Board"};
  frame.setTextFont(1);
  frame.setTextColor(TFT_DARKGREY);
  for (int i = 0; i < CARDS; i++) {
    frame.setTextColor(i == card ? TFT_WHITE : TFT_DARKGREY);
    frame.drawString(TITLES[i], 8 + i * 60, 50);
  }
  frame.drawFastHLine(8 + card * 60, 59, frame.textWidth(TITLES[card]), TFT_WHITE);
  if (card == 0) drawNearby(64);
  else if (card == 1) drawLatest(64);
  else drawBoard(64);
  drawHints("next page", lockPinSet() ? "card, hold: lock" : "next card");
  pushFrame();
}

void enter() {
  lastDrawMs = 0;
  Serial.println("[screen] Home");
}

void tick(uint32_t now, const Input &in) {
  bool dirty = false;
  if (in.lowerShort) card = (card + 1) % CARDS, dirty = true;
  if (in.lowerLong && lockPinSet()) {
    lockNow();
    return;
  }
  if (detectChanges() != seenChanges || secLogChanges() != seenLog) dirty = true;
  if (dirty || now - lastDrawMs >= 1000) {
    seenChanges = detectChanges();
    seenLog = secLogChanges();
    lastDrawMs = now;
    draw();
  }
}

}  // namespace

const Page homePage = {"Home", enter, [] {}, tick, PAGE_MAIN};
