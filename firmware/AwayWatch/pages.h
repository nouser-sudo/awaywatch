#pragma once
// Every screen of the device is a Page. The main loop calls enter() when it
// becomes visible, tick() continuously while it is visible (draw and push a
// frame there), and leave() before switching away.
//
// Buttons (see input.h):
//   main pages (MAIN_PAGES: Home, Detect, WiFi, Bluetooth, Radar, iPhone, Battery):
//     upper tap: next main page ("2/6" in the header)    hold upper: the menu
//   other pages:
//     lower tap: next / scroll      hold lower: previous, or the page's second action
//     upper tap: open / do          hold upper: back to the menu
//   the menu: hold upper closes the group / section, then goes back where you were
// Games get both buttons as controls; holding both for 1 s leaves.

#include <Arduino.h>
#include "input.h"

enum PageFlags : uint8_t {
  PAGE_MAIN = 1,        // in the upper-button cycle (MAIN_PAGES)
  PAGE_GAME = 2,        // both buttons are game controls; hold both 1 s to leave
  PAGE_STAY_AWAKE = 4,  // the screen never times out on this page
  PAGE_NO_NIGHT = 8,    // keeps its colours and brightness in night mode (the flashlight)
  PAGE_EXIT_BACK = 16,  // a game opened from another page: "hold both" goes back there, not to the menu
  PAGE_OWN_BACK = 32,   // the page handles "hold upper" itself (a list that steps back a level first)
};

struct Page {
  const char *name;
  void (*enter)();
  void (*leave)();
  void (*tick)(uint32_t nowMs, const Input &in);
  uint8_t flags;
};

// ---- navigation (apps.cpp) ----
void openPage(const Page *p);
void goMenu();       // the menu, remembering where we came from
void goHome();       // the Home status screen
void goBack();       // from the menu back to where we came from (Home if nowhere)
void nextMainPage(); // the next main page that is switched on in Settings
void alertOpen(const Page *p);  // for background jobs (a timer going off): wake the screen and show p
const Page *currentPage();
const Page *previousPage();  // the page before the menu was opened
const Page *findPage(const char *name);  // case-insensitive prefix match
// A game that needs both buttons held together (Moon hopper's boost) turns the
// "hold both for 1 s: quit" off while it does; opening another page turns it on again.
void gameUsesBothButtons(bool on);
bool gameBothButtonsBusy();

// ---- the registry (apps.cpp): one line per app ----
struct AppEntry {
  const char *section;
  const Page *page;
  const char *group;  // a sub-group inside the section (Games), or nullptr; one group's entries sit together
};
extern const AppEntry APPS[];
extern const int APP_COUNT;
void runServices(uint32_t nowMs);        // background jobs: runtime counter, pet, timers...

// ---- pages ----
extern const Page *const MAIN_PAGES[];  // the upper-button cycle, in order (MAIN_PAGE_COUNT, settings.h)
extern const Page homePage, menuPage, settingsPage, aboutPage;
extern const Page wifiPage, blePage, radarPage;
