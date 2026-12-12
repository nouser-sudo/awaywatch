// The list of apps in the menu, background services, and page switching.
//
// Main pages (MAIN_PAGES): the upper button cycles them; hold it for the menu.
// Other apps: lower tap next, upper tap open / do, hold upper back to the menu.
// The menu goes back where you were. Games use both buttons as controls;
// holding both for 1 s leaves a game.

#include "pages.h"
#include "display.h"
#include "settings.h"
#include "wifi_link.h"
#include "tools.h"
#include "games.h"
#include "scan_wifi.h"
#include "scan_ble.h"
#include "scanner_pages.h"
#include "security_pages.h"
#include "sniff.h"
#include "seclog.h"
#include "detect.h"

// ---- the registry ---------------------------------------------------------------
// Add a page here and it appears in the menu under its section; the sections
// show in the order they first appear here. Detection comes first: that is
// what AwayWatch is for.
const AppEntry APPS[] = {
    {"Detect", &detectPage},       // surveillance gear: ALPR cameras, body cams, smart glasses, skimmers, drones...
    {"Detect", &trackersPage},     // AirTag-style trackers following you
    {"Detect", &camerasPage},      // listen-only signs of hidden WiFi cameras
    {"Detect", &attackPage},       // WiFi disconnect floods and Bluetooth spam
    {"Detect", &probePage},        // Leak watch: what nearby devices give away
    {"Alerts", &secLogPage},       // everything found, newest first; the menu badges unseen ones
    {"Alerts", &alertSetPage},     // snooze, ignore list, filters
    {"Find", &finderPage},         // warmer / colder towards one device
    {"Find", &radarPage},
    {"Find", &walkerPage},
    {"Scan", &wifiPage},
    {"Scan", &blePage},
    {"Scan", &channelsPage},
    {"Scan", &historyPage},
    {"Network", &myNetPage},       // passive: how well a network you trust is protected
    {"Network", &karmaPage},       // transmits (probe requests for a made-up name), only when you start it
    {"Phone", &phonePage},         // the iPhone: battery, distance, music, AirPods (a paired Bluetooth link)
    {"Tools", &clockPage},
    {"Tools", &timerPage},
    {"Tools", &stopwatchPage},
    {"Tools", &focusPage},
    {"Tools", &batteryPage},
    {"Tools", &flashlightPage},
    {"Tools", &dicePage},
    {"Games", &petPage, "Sprig"},
    {"Games", &berriesPage, "Sprig"},
    {"Games", &gardenPage, "Sprig"},
    {"Games", &slingPage, "Sprig"},
    {"Games", &radioCityPage, "Idle"},  // town, aquarium, weather and night sky of the radios nearby
    {"Games", &millPage, "Idle"},
    {"Games", &mossPage, "Idle"},
    {"Games", &pebblePage, "Idle"},
    {"Games", &delvePage, "Idle"},      // Root Delve: an idle dungeon crawler
    {"Games", &safariPage, "Radio"},    // Radio safari: hold its page open while you walk around
    {"Games", &signalHuntPage, "Radio"},
    {"Games", &surferPage, "Radio"},
    {"Games", &paddlePage, "Arcade"},
    {"Games", &shooterPage, "Arcade"},
    {"Games", &snakePage, "Arcade"},
    {"Games", &bricksPage, "Arcade"},
    {"Games", &cavePage, "Arcade"},
    {"Games", &lanternPage, "Arcade"},
    {"Games", &landerPage, "Arcade"},
    {"Games", &stackerPage, "Puzzle & timing"},
    {"Games", &routerGamePage, "Puzzle & timing"},
    {"Games", &quickDrawPage, "Puzzle & timing"},
    {"Games", &towerPage, "Puzzle & timing"},
    {"Games", &sweeperPage, "Puzzle & timing"},
    {"Games", &rhythmPage, "Puzzle & timing"},
    {"Games", &duelPage, "Puzzle & timing"},
    {"System", &settingsPage},
    {"System", &lockSetPage},      // PIN lock, duress PIN, privacy mode
    {"System", &aboutPage},
};
const int APP_COUNT = sizeof(APPS) / sizeof(APPS[0]);

// The upper-button cycle. New main pages go at the END: settings store them by
// position (a bitmask and a number).
const Page *const MAIN_PAGES[MAIN_PAGE_COUNT] = {&homePage, &detectPage, &wifiPage, &blePage, &radarPage, &phonePage, &batteryPage};



// Background jobs that run whatever page is showing. Keep each one tiny.
void runServices(uint32_t now) {
  powerService(now);    // USB power or battery (before the battery and display checks use it)
  settingsService(now);
  displayService(now);  // night mode and battery: dims / tints the screen when they change
  secLogService(now);   // loads / saves the Security log once the flash is mounted
  wifiLinkService(now);
  wifiScanService(now);
  sniffService(now);    // listen-only frame capture, only while a page that needs it is open
  bleScanService(now);
  btSpamService(now);   // Bluetooth spam floods, whenever the Bluetooth scanner runs
  detectService(now);   // surveillance signatures, verdicts and alerts
  historyService(now);  // counts what the scanners heard each minute; never starts them
  timersService(now);
  batteryService(now);
  phoneService(now);    // the link to a paired iPhone (nothing until one is paired)
  petService(now);
  delveService(now);    // Root Delve: pauses while closed; notices new radios meanwhile
  lockService(now);     // auto-lock after the screen has been off
}

// ---- navigation -----------------------------------------------------------------

namespace {
const Page *current = nullptr;
const Page *previous = nullptr;  // the page before the menu was opened

int mainIndex(const Page *p) {
  for (int i = 0; i < MAIN_PAGE_COUNT; i++)
    if (MAIN_PAGES[i] == p) return i;
  return -1;
}
}  // namespace

const Page *currentPage() { return current; }
static bool bothBusy = false;
void gameUsesBothButtons(bool on) { bothBusy = on; }
bool gameBothButtonsBusy() { return bothBusy; }
const Page *previousPage() { return previous; }

void openPage(const Page *p) {
  if (!p || p == current) return;
  bothBusy = false;
  if (current) {
    current->leave();
    if (current != &menuPage) previous = current;
  }
  current = p;
  int mi = mainIndex(p);
  if (mi >= 0) {  // "2/6" in the header: position among the main pages switched on
    int pos = 0, count = 0;
    for (int i = 0; i < MAIN_PAGE_COUNT; i++)
      if (settings.mainPages & (1 << i)) {
        count++;
        if (i <= mi) pos++;
      }
    snprintf(pageLabel, sizeof pageLabel, "%d/%d", max(pos, 1), max(count, 1));
  } else {
    pageLabel[0] = 0;
  }
  Serial.printf("[ui] open %s\n", p->name);
  inputSwallow();  // the press that got us here doesn't count on the new page
  p->enter();
}

void goMenu() { openPage(&menuPage); }
void goHome() { openPage(&homePage); }

void goBack() {
  if (previous && previous != &lockPage && previous != &alertCardPage) openPage(previous);
  else goHome();
}

void nextMainPage() {
  int start = mainIndex(current);
  for (int k = 1; k <= MAIN_PAGE_COUNT; k++) {
    int i = ((start < 0 ? -1 : start) + k + MAIN_PAGE_COUNT) % MAIN_PAGE_COUNT;
    if (settings.mainPages & (1 << i)) {
      openPage(MAIN_PAGES[i]);
      return;
    }
  }
}

const Page *findPage(const char *name) {
  size_t n = strlen(name);
  if (!n) return nullptr;
  if (!strncasecmp(name, "menu", n)) return &menuPage;
  if (!strncasecmp(name, "home", n)) return &homePage;
  for (int i = 0; i < APP_COUNT; i++)
    if (!strncasecmp(APPS[i].page->name, name, n)) return APPS[i].page;
  return nullptr;
}
