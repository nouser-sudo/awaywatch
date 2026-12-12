// PC version of page_phone.cpp. The board pairs with the iPhone itself and
// reads its battery, model and clock over Bluetooth (Apple's notification
// service). On a PC, Windows owns Bluetooth pairing, so the PC version can't
// do that; it shows what it can hear without pairing: AirPods' battery.
#include "pages.h"
#include "display.h"
#include "scan_ble.h"
#include "tools.h"

namespace {
constexpr uint16_t HEADER_COLOR = TFT_SKYBLUE;
uint32_t drawnMs = 0;

void line(const char *s, int y, int font, uint16_t color) {
  frame.setTextFont(font);
  frame.setTextColor(color);
  frame.setTextDatum(TL_DATUM);
  drawClipped(s, 8, y, SCREEN_W - 16);
}

void draw() {
  frame.fillSprite(TFT_BLACK);
  drawHeader("iPhone", "PC version", HEADER_COLOR);
  line("The iPhone link needs the board: on a PC,", 26, 2, TFT_LIGHTGREY);
  line("Windows keeps Bluetooth pairing to itself.", 44, 2, TFT_LIGHTGREY);
  AirPodsInfo ap;
  if (airpodsNearby(ap, 30000, -75)) {
    char l[8] = "-", r[8] = "-", c[8] = "-", buf[64];
    if (ap.left >= 0) snprintf(l, sizeof l, "%d%%%s", ap.left, ap.chargingLeft ? "+" : "");
    if (ap.right >= 0) snprintf(r, sizeof r, "%d%%%s", ap.right, ap.chargingRight ? "+" : "");
    if (ap.box >= 0) snprintf(c, sizeof c, "%d%%%s", ap.box, ap.chargingBox ? "+" : "");
    snprintf(buf, sizeof buf, "%s: L %s  R %s  case %s", airpodsModelName(ap.model), l, r, c);
    line(buf, 80, 2, TFT_WHITE);
  } else {
    line("Listening for AirPods' battery broadcasts...", 80, 2, TFT_DARKGREY);
  }
  pushFrame();
}

void enter() {
  bleScanAcquire();  // listening only, for AirPods' battery broadcasts
  drawnMs = 0;
  Serial.println("[screen] iPhone: PC version (no phone link)");
}
void leave() { bleScanRelease(); }
void tick(uint32_t now, const Input &) {
  if (!drawnMs || now - drawnMs >= 1000) {
    drawnMs = now ? now : 1;
    draw();
  }
}
}  // namespace

void phoneService(uint32_t) {}
void phoneForget() {}  // the PC version never pairs a phone

const Page phonePage = {"iPhone", enter, leave, tick, PAGE_MAIN};
