// PIN lock, duress PIN, wipe, privacy mode (declared in detect.h).
//
// The PIN is 4 digits, entered with the two buttons:
//   lower tap: digit up      hold lower: digit down (keep holding: keeps going)
//   upper tap: next digit    hold upper: back one digit
// Only a salted SHA-256 hash of each PIN is kept (Preferences "lock").
// Wrong PINs: from the 3rd one on, a wait that doubles each time (5 s up to
// 5 min); with "Wipe after 10 wrong" on, the 10th wipes the Security log, the
// detector's memory and ignore list, and the paired iPhone. The count survives
// restarts, so switching off and on doesn't reset it.
// Duress PIN: unlocks as normal but wipes the same things first, quietly.

#include <Preferences.h>
#include <mbedtls/sha256.h>
#include "detect.h"
#include "display.h"
#include "settings.h"
#include "seclog.h"
#include "tools.h"  // phoneForget

namespace {

Preferences prefs;
bool loaded = false, locked = false;
uint8_t salt[16], pinHash[32], duressHash[32];
bool havePin = false, haveDuress = false;
uint8_t fails = 0;
uint32_t waitUntilMs = 0;

void hashPin(const uint8_t d[4], uint8_t out[32]) {
  mbedtls_sha256_context c;
  mbedtls_sha256_init(&c);
  mbedtls_sha256_starts_ret(&c, 0);
  mbedtls_sha256_update_ret(&c, salt, sizeof salt);
  const char tag[] = "awaywatch-pin";
  mbedtls_sha256_update_ret(&c, (const uint8_t *)tag, sizeof tag - 1);
  mbedtls_sha256_update_ret(&c, d, 4);
  mbedtls_sha256_finish_ret(&c, out);
  mbedtls_sha256_free(&c);
}

bool sameHash(const uint8_t a[32], const uint8_t b[32]) {
  uint8_t diff = 0;
  for (int i = 0; i < 32; i++) diff |= a[i] ^ b[i];
  return !diff;
}

void load() {
  if (loaded) return;
  loaded = true;
  if (!prefs.begin("lock", false)) return;
  if (prefs.getBytesLength("salt") == sizeof salt) prefs.getBytes("salt", salt, sizeof salt);
  else {
    for (auto &b : salt) b = (uint8_t)esp_random();
    prefs.putBytes("salt", salt, sizeof salt);
  }
  havePin = prefs.getBytesLength("pin") == 32 && prefs.getBytes("pin", pinHash, 32) == 32;
  haveDuress = prefs.getBytesLength("duress") == 32 && prefs.getBytes("duress", duressHash, 32) == 32;
  fails = prefs.getUChar("fails", 0);
  locked = havePin && (settings.lockAtStart || prefs.getBool("locked", false));
}

void setLocked(bool on) {
  locked = on;
  prefs.putBool("locked", on);
}

void setFails(uint8_t n) {
  fails = n;
  prefs.putUChar("fails", n);
}

uint32_t waitAfter(uint8_t f) {  // how long to wait after f wrong PINs
  if (f < 3) return 0;
  uint32_t s = 5u << min<uint8_t>(f - 3, 6);
  return min<uint32_t>(s, 300) * 1000;
}

// ---- entering 4 digits -------------------------------------------------------------

struct PinEntry {
  uint8_t d[4];
  int pos = 0, cur = 0;
  void reset() { pos = cur = 0; }
  // true when the 4th digit was just taken; cancel: hold upper with nothing entered
  bool handle(const Input &in, bool &cancel) {
    cancel = false;
    if (in.lowerShort) cur = (cur + 1) % 10;
    if (in.lowerLong || in.lowerRepeat) cur = (cur + 9) % 10;
    if (in.upperLong) {
      if (pos == 0) cancel = true;
      else cur = d[--pos];
    }
    if (in.upperShort) {
      d[pos++] = cur;
      cur = 0;
      if (pos == 4) {
        pos = 0;
        return true;
      }
    }
    return false;
  }
  void draw(int y) const {
    for (int i = 0; i < 4; i++) {
      int x = SCREEN_W / 2 - 98 + i * 50;
      bool here = i == pos;
      frame.drawRoundRect(x, y, 44, 50, 6, here ? TFT_YELLOW : TFT_DARKGREY);
      frame.setTextDatum(MC_DATUM);
      frame.setTextFont(4);
      if (i < pos) {
        frame.setTextColor(TFT_LIGHTGREY);
        frame.drawString("*", x + 22, y + 27);
      } else if (here) {
        char c[2] = {(char)('0' + cur), 0};
        frame.setTextColor(TFT_WHITE);
        frame.drawString(c, x + 22, y + 26);
      }
    }
    frame.setTextDatum(TL_DATUM);
  }
};

// ---- the lock screen ---------------------------------------------------------------

PinEntry entry;
char lockMsg[48] = "";
uint32_t lockDrawMs = 0;
const Page *resumePage = nullptr;

void unlock() {
  setLocked(false);
  setFails(0);
  Serial.println("[lock] unlocked");
  const Page *p = resumePage && resumePage != &lockPage ? resumePage : &homePage;
  resumePage = nullptr;
  openPage(p);
}

void check(uint32_t now) {
  uint8_t h[32];
  hashPin(entry.d, h);
  if (havePin && sameHash(h, pinHash)) {
    unlock();
    return;
  }
  if (haveDuress && sameHash(h, duressHash)) {
    lockWipe(nullptr);  // quietly: nothing on screen says so
    unlock();
    return;
  }
  setFails(fails + 1);
  Serial.printf("[lock] wrong PIN (%u in a row)\n", fails);
  if (settings.wipeAfter10 && fails >= 10) {
    lockWipe("10 wrong PINs in a row");
    setFails(0);
    snprintf(lockMsg, sizeof lockMsg, "Wrong PIN. Data wiped.");
    return;
  }
  waitUntilMs = now + waitAfter(fails);
  if (settings.wipeAfter10 && fails >= 5)
    snprintf(lockMsg, sizeof lockMsg, "Wrong PIN. %u more and data is wiped.", 10 - fails);
  else snprintf(lockMsg, sizeof lockMsg, "Wrong PIN.");
}

void lockEnter() {
  load();
  entry.reset();
  lockDrawMs = 0;
  if (!resumePage) resumePage = previousPage();
  waitUntilMs = millis() + waitAfter(fails);
  Serial.println("[screen] Locked");
}

void lockTick(uint32_t now, const Input &in) {
  if (!locked) {
    unlock();
    return;
  }
  bool waiting = (int32_t)(waitUntilMs - now) > 0;
  bool cancel;
  if (!waiting && entry.handle(in, cancel)) check(now);
  if (in.any() || now - lockDrawMs >= 250) {
    lockDrawMs = now;
    frame.fillSprite(TFT_BLACK);
    drawHeader("Locked", "", 0x7800);
    frame.setTextFont(2);
    frame.setTextColor(TFT_LIGHTGREY);
    frame.setTextDatum(TC_DATUM);
    frame.drawString("Enter the PIN", SCREEN_W / 2, 22);
    entry.draw(44);
    frame.setTextDatum(TC_DATUM);
    if (waiting) {
      char t[48];
      snprintf(t, sizeof t, "Wait %lus", (unsigned long)((waitUntilMs - now) / 1000 + 1));
      frame.setTextColor(TFT_ORANGE);
      frame.drawString(t, SCREEN_W / 2, 102);
    } else if (lockMsg[0]) {
      frame.setTextColor(TFT_ORANGE);
      frame.drawString(lockMsg, SCREEN_W / 2, 102);
    }
    frame.setTextColor(TFT_DARKGREY);
    frame.setTextFont(1);
    frame.drawString("lower: digit +1 (hold: -1)   upper: next   hold upper: back", SCREEN_W / 2, 124);
    frame.setTextDatum(TL_DATUM);
    drawHints("next digit", "digit +1");
    pushFrame();
  }
}

// ---- Lock & privacy settings -------------------------------------------------------

enum Mode : uint8_t { M_ROWS, M_NEW1, M_NEW2, M_DURESS1, M_DURESS2 };
enum Row : uint8_t { R_PIN, R_PIN_OFF, R_DURESS, R_AT_START, R_SCREEN_OFF, R_WIPE, R_PRIVACY, R_LOCK_NOW, R_DONE, R_COUNT };
const char *const LABELS[] = {"Set / change PIN", "Turn the PIN off", "Duress PIN", "Lock at start",
                              "Lock when screen off", "Wipe after 10 wrong", "Privacy mode", "Lock now", "Done"};
Mode mode = M_ROWS;
int sel = 0;
bool confirm = false;
uint8_t first[4];
char setMsg[48] = "";
PinEntry setEntry;
uint32_t setDrawMs = 0;

void value(int r, char *out, size_t n) {
  static const char *ON_OFF[] = {"off", "on"};
  switch (r) {
    case R_PIN: snprintf(out, n, havePin ? "set" : "none"); break;
    case R_PIN_OFF: snprintf(out, n, !havePin ? "-" : confirm ? "press again" : "press top"); break;
    case R_DURESS: snprintf(out, n, !havePin ? "set a PIN first" : haveDuress ? (confirm ? "press again: remove" : "set") : "none"); break;
    case R_AT_START: snprintf(out, n, "%s", ON_OFF[settings.lockAtStart]); break;
    case R_SCREEN_OFF: snprintf(out, n, "%s", ON_OFF[settings.autoLockIdx ? 1 : 0]); break;
    case R_WIPE: snprintf(out, n, "%s", ON_OFF[settings.wipeAfter10]); break;
    case R_PRIVACY: snprintf(out, n, settings.privacy ? "on: addresses masked" : "off"); break;
    case R_LOCK_NOW: snprintf(out, n, havePin ? "press top" : "set a PIN first"); break;
    case R_DONE: snprintf(out, n, "back to menu"); break;
  }
}

void doRow() {
  bool wasConfirm = confirm;
  confirm = false;
  setMsg[0] = 0;
  switch (sel) {
    case R_PIN: mode = M_NEW1; setEntry.reset(); return;
    case R_PIN_OFF:
      if (!havePin) return;
      if (!wasConfirm) { confirm = true; return; }
      havePin = haveDuress = false;
      prefs.remove("pin");
      prefs.remove("duress");
      setLocked(false);
      snprintf(setMsg, sizeof setMsg, "PIN turned off.");
      Serial.println("[lock] PIN turned off");
      return;
    case R_DURESS:
      if (!havePin) return;
      if (haveDuress) {
        if (!wasConfirm) { confirm = true; return; }
        haveDuress = false;
        prefs.remove("duress");
        snprintf(setMsg, sizeof setMsg, "Duress PIN removed.");
        return;
      }
      mode = M_DURESS1;
      setEntry.reset();
      return;
    case R_AT_START: settings.lockAtStart = !settings.lockAtStart; break;
    case R_SCREEN_OFF: settings.autoLockIdx = settings.autoLockIdx ? 0 : 1; break;
    case R_WIPE: settings.wipeAfter10 = !settings.wipeAfter10; break;
    case R_PRIVACY: settings.privacy = !settings.privacy; break;
    case R_LOCK_NOW: if (havePin) lockNow(); return;
    case R_DONE: goMenu(); return;
  }
  settingsSave();
  char v[32];
  value(sel, v, sizeof v);
  Serial.printf("[settings] %s = %s\n", LABELS[sel], v);
}

void pinDone() {  // 4 digits entered in one of the PIN modes
  uint8_t h[32];
  switch (mode) {
    case M_NEW1:
    case M_DURESS1:
      memcpy(first, setEntry.d, 4);
      mode = mode == M_NEW1 ? M_NEW2 : M_DURESS2;
      return;
    case M_NEW2:
    case M_DURESS2: {
      bool duress = mode == M_DURESS2;
      mode = M_ROWS;
      if (memcmp(first, setEntry.d, 4)) {
        snprintf(setMsg, sizeof setMsg, "The two didn't match. Not changed.");
        return;
      }
      hashPin(setEntry.d, h);
      if (duress) {
        if (havePin && sameHash(h, pinHash)) {
          snprintf(setMsg, sizeof setMsg, "Must differ from the PIN.");
          return;
        }
        memcpy(duressHash, h, 32);
        haveDuress = true;
        prefs.putBytes("duress", h, 32);
        snprintf(setMsg, sizeof setMsg, "Duress PIN set.");
      } else {
        if (haveDuress && sameHash(h, duressHash)) {
          snprintf(setMsg, sizeof setMsg, "Must differ from the duress PIN.");
          return;
        }
        memcpy(pinHash, h, 32);
        havePin = true;
        prefs.putBytes("pin", h, 32);
        setFails(0);
        snprintf(setMsg, sizeof setMsg, "PIN set.");
      }
      Serial.printf("[lock] %s set\n", duress ? "duress PIN" : "PIN");
      return;
    }
    default: return;
  }
}

void drawSet() {
  frame.fillSprite(TFT_BLACK);
  if (mode != M_ROWS) {
    const char *t = mode == M_NEW1      ? "New PIN"
                    : mode == M_NEW2    ? "New PIN again"
                    : mode == M_DURESS1 ? "Duress PIN"
                                        : "Duress PIN again";
    drawHeader(t, "hold top: back", 0x7800);
    frame.setTextFont(2);
    frame.setTextColor(TFT_LIGHTGREY);
    frame.setTextDatum(TC_DATUM);
    frame.drawString(mode >= M_DURESS1 ? "Unlocks, but wipes the logs quietly first" : "4 digits", SCREEN_W / 2, 22);
    setEntry.draw(44);
    frame.setTextDatum(TC_DATUM);
    frame.setTextColor(TFT_DARKGREY);
    frame.setTextFont(1);
    frame.drawString("lower: digit +1 (hold: -1)   upper: next   hold upper: back", SCREEN_W / 2, 124);
    frame.setTextDatum(TL_DATUM);
    drawHints("next digit", "digit +1");
    pushFrame();
    return;
  }
  drawHeader("Lock & privacy", "hold top: menu", 0x7800);
  frame.setTextFont(2);
  for (int r = 0; r < R_COUNT; r++) {
    int y = 18 + r * 15;
    if (r == sel) frame.fillRoundRect(2, y, SCREEN_W - 8, 15, 3, 0x1A5F);
    frame.setTextColor(r == sel ? TFT_WHITE : TFT_LIGHTGREY);
    frame.setTextDatum(TL_DATUM);
    frame.drawString(LABELS[r], 8, y);
    char v[32];
    value(r, v, sizeof v);
    frame.setTextColor(r == sel ? TFT_YELLOW : TFT_SKYBLUE);
    frame.setTextDatum(TR_DATUM);
    frame.drawString(v, SCREEN_W - 8, y);
  }
  frame.setTextDatum(TL_DATUM);
  if (setMsg[0]) {
    frame.fillRect(0, SCREEN_H - 30, 200, 14, TFT_BLACK);
    frame.setTextColor(TFT_GREENYELLOW);
    frame.setTextFont(1);
    frame.drawString(setMsg, 6, SCREEN_H - 12);
  }
  drawHints("do", "next");
  pushFrame();
}

void setEnter() {
  load();
  mode = M_ROWS;
  confirm = false;
  setMsg[0] = 0;
  setDrawMs = 0;
  Serial.println("[screen] Lock & privacy");
}

void setTick(uint32_t now, const Input &in) {
  if (mode != M_ROWS) {
    bool cancel;
    if (setEntry.handle(in, cancel)) pinDone();
    if (cancel) mode = M_ROWS;
  } else {
    if (in.upperLong) {
      goMenu();
      return;
    }
    if (in.lowerShort) sel = (sel + 1) % R_COUNT, confirm = false;
    if (in.lowerLong || in.lowerRepeat) sel = (sel + R_COUNT - 1) % R_COUNT, confirm = false;
    if (in.upperShort) doRow();
  }
  if (in.any() || in.lowerRepeat || now - setDrawMs >= 1000) {
    setDrawMs = now;
    drawSet();
  }
}

}  // namespace

bool lockActive() {
  load();
  return locked;
}

bool lockPinSet() {
  load();
  return havePin;
}

void lockNow() {
  load();
  if (!havePin) return;
  if (!locked) Serial.println("[lock] locked");
  resumePage = currentPage() == &lockPage ? resumePage : currentPage();
  setLocked(true);
  openPage(&lockPage);
}

void lockScreenOff() {
  load();
  if (havePin && settings.autoLockIdx && !locked) {
    resumePage = currentPage();
    setLocked(true);
    Serial.println("[lock] locked (screen off)");
  }
}

void lockService(uint32_t) { load(); }

void lockWipe(const char *why) {
  secLogWipe();
  detectForgetMemory();
  phoneForget();
  Serial.println("[lock] wiped: Security log, detector memory, ignore list, paired iPhone");
  if (why) secLogAdd(3, "lock", 0, "Wiped after %s.", why);
}

bool privacyOn() { return settings.privacy; }

const Page lockPage = {"Locked", lockEnter, [] {}, lockTick, PAGE_OWN_BACK};
const Page lockSetPage = {"Lock & privacy", setEnter, [] {}, setTick, PAGE_OWN_BACK};
