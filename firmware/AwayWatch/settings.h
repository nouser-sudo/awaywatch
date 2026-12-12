#pragma once
// Settings you can change on the device (Settings page), kept in flash so
// they survive restarts, plus the board's total-runtime counter.
//
// Deliberately NOT here: the WiFi details (optional, in awaywatch_config.h) and
// the PIN (lock.cpp keeps only a salted hash of it, in its own flash record).

#include <Arduino.h>

// The main pages, in MAIN_PAGES order (apps.cpp): the upper button cycles them.
constexpr int MAIN_PAGE_COUNT = 7;  // Home, Detect, WiFi, Bluetooth, Radar, iPhone, Battery

struct Settings {
  uint8_t version = 1;
  uint8_t brightness = 8;     // 1..10
  uint8_t timeoutIdx = 2;     // screen off after: 0 never, 1 = 1 min, 2 = 5 min, 3 = 15 min
  bool flip = false;          // false: USB-C on the right
  int8_t tzHalfHours = 0;     // time zone, in half hours from UTC (-24..+28)
  bool dst = false;           // daylight saving: +1 hour
  bool hideHidden = false;    // hide WiFi networks with no name
  uint8_t minSignalIdx = 0;   // hide signals weaker than: 0 off, 1 -90, 2 -80, 3 -70 dBm
  bool showAddresses = true;  // show addresses of unnamed devices
  bool fahrenheit = false;    // temperatures in °F instead of °C
  uint8_t nightIdx = 2;       // night mode (dim, red): 0 off, 1 = 21-07 h, 2 = 22-07 h, 3 = 23-07 h, 4 always
  bool batterySaver = true;   // on battery: dimmer, screen off sooner, fewer background listens
  // ---- alerts (detect.cpp) ----
  bool alertPopup = true;     // a new finding takes over the screen (the alert card)
  uint8_t alertLevel = 1;     // which findings alert: 0 all, 1 medium and high, 2 high only
  uint8_t autoSnoozeIdx = 1;  // snooze a device by itself after it alerted: 0 never, 1 = 5 times, 2 = 10 times
  uint32_t typeOff = 0;       // bit per DetectType (detect.h): types switched off (not shown, not logged)
  bool buzz = false;          // unused for now (the board has no buzzer); keeps the layout for later
  // ---- lock and privacy (lock.cpp) ----
  bool lockAtStart = true;    // with a PIN set: locked after every start
  uint8_t autoLockIdx = 1;    // with a PIN set: lock when the screen goes off: 0 never, 1 always
  bool privacy = false;       // privacy mode: hardware addresses and device names masked on screen
  bool bgWatch = true;        // the detector listens in the background, whatever page is open
  bool wipeAfter10 = true;    // with a PIN set: 10 wrong PINs in a row wipe the logs and memory
  uint8_t mainPages = (1 << MAIN_PAGE_COUNT) - 1;  // which main pages the upper button cycles (bit = position)
  uint8_t startPage = 1;      // 0 the menu, 1..MAIN_PAGE_COUNT = that main page (1 = Home)
  uint8_t mainPagesKnown = MAIN_PAGE_COUNT;  // main pages these settings knew of: newer ones start in the cycle
  // New fields go at the END so older saved settings still load.
};
constexpr uint8_t ALL_MAIN_PAGES = (1 << MAIN_PAGE_COUNT) - 1;
extern Settings settings;
// A temperature (given in °C) in the unit chosen in Settings, and that unit's letter.
inline float shownTemp(float celsius) { return settings.fahrenheit ? celsius * 9.0f / 5.0f + 32.0f : celsius; }
inline char tempUnit() { return settings.fahrenheit ? 'F' : 'C'; }

void settingsBegin();     // load settings, count this boot
void settingsSave();      // write now
void settingsReset();     // back to defaults (and save)
void settingsService(uint32_t nowMs);  // call every loop: saves the runtime counter every minute

uint32_t totalRuntimeS();  // seconds this board has been on, over its whole life
uint32_t bootCount();
uint32_t screenTimeoutMs();  // 0 = never (on battery with the saver on: 5 min at most)
int minSignalDbm();          // -127 = no filter
long tzOffsetSeconds();      // the paired iPhone's time zone once it has sent one, else Settings'
void setKnownTimeZone(long offsetSeconds);  // from the iPhone (daylight saving already included)
bool knownTimeZone();

// Prints free internal RAM, its low-water mark, the largest free block and free PSRAM.
void logMemory(const char *when);
