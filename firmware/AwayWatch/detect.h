#pragma once
// AwayWatch's detector: watches the shared PASSIVE scanners (scan_wifi.h,
// scan_ble.h) in the background for known surveillance gear and hacking
// gadgets, grades each finding, and decides whether to alert.
//
//   signatures   what each kind of device gives away over the air: a WiFi
//                network name, a maker's hardware-address prefix, a Bluetooth
//                maker or service number, a Bluetooth name (detect.cpp's SIGS).
//                Each carries a confidence: HIGH (an official registry number
//                that only that device type uses), MEDIUM (consistent public
//                research), LOW (a hint that other things can share).
//   verdicts     NEW (first time ever), MET BEFORE (heard on an earlier day or
//                boot), FOLLOWING (around 10+ min, or back again after a break
//                of 3+ min within the hour), SPAM FLOOD (many new ones of one
//                kind in a minute: someone faking them).
//   alerts       a finding that passes the filters (type on, confidence high
//                enough, not snoozed, not ignored) pops up the alert card.
//                Snooze one device or all alerts for 10 min to 4 h; a device
//                that alerted 5 (or 10) times snoozes itself; ignore it forever.
//
// Lock and privacy (lock.cpp) are declared here too: they share the "wipe".
//
// Nothing here transmits.

#include <Arduino.h>
#include "pages.h"

enum DetectType : uint8_t {
  DT_TRACKER,   // item trackers (AirTag away from owner, Tile, SmartTag, Google)
  DT_ALPR,      // licence-plate cameras (Flock and the like)
  DT_BODYCAM,   // police body cameras, tasers, in-car video
  DT_GLASSES,   // camera glasses (Meta / Ray-Ban)
  DT_DRONE,     // drones broadcasting Remote ID
  DT_SKIMMER,   // cheap serial Bluetooth modules, as used in card skimmers
  DT_HACKTOOL,  // Flipper Zero, Pwnagotchi, WiFi Pineapple...
  DT_COUNT
};
enum Confidence : uint8_t { CONF_LOW, CONF_MED, CONF_HIGH };
enum Verdict : uint8_t { V_NEW, V_MET_BEFORE, V_FOLLOWING, V_SPAM };

const char *detectTypeName(DetectType t);   // "Tracker", "ALPR camera"...
const char *confidenceName(Confidence c);   // "low", "medium", "high"
const char *verdictName(Verdict v);         // "NEW", "MET BEFORE"...
uint16_t verdictColor(Verdict v);

constexpr int DETECT_MAX = 48;  // findings kept (the oldest unheard one goes)
struct Finding {
  uint8_t addr[6];
  bool wifi;               // a WiFi access point (else a Bluetooth device)
  DetectType type;
  Confidence conf;
  Verdict verdict;
  char what[28];           // "Flock ALPR camera"
  char why[40];            // what gave it away: "WiFi name Flock-..."
  char name[24];           // its name, "" if none
  int8_t rssi;
  uint32_t firstMs, lastMs;  // this run (first heard, last heard)
  uint32_t visits;         // separate times it came back (a gap of 3+ min between)
  uint32_t alerts;         // times it popped up
  uint32_t snoozeUntilMs;  // 0: not snoozed
  bool alerting;           // passes the filters right now
};

void detectService(uint32_t nowMs);   // every loop (runServices)
int detectSnapshot(Finding *out, int max, bool activeOnly);  // newest first; activeOnly: heard in the last 2 min
bool detectGet(const uint8_t addr[6], Finding &out);
uint32_t detectChanges();             // goes up with every new or changed finding
int detectNearby(int *perType);       // heard in the last 2 min (perType: DT_COUNT counts, may be nullptr)
int detectAlertingNow();              // nearby, passing the filters, not snoozed
bool detectWatching();                // the background watch is listening right now
const char *detectWatchText();        // "watching", "saving battery: next look in 40 s"...

// What the alert card and the Detect list can do to a finding.
void detectSnooze(const uint8_t addr[6], uint32_t ms);
void detectIgnore(const uint8_t addr[6]);  // forever (kept in flash); detectClearIgnored() forgets them all
int detectIgnoredCount();
void detectClearIgnored();
void detectSnoozeAll(uint32_t ms);         // 0 = stop snoozing
uint32_t detectSnoozeAllLeftMs();
bool detectPassesFilters(const Finding &f);
// The finding the alert card shows (set just before it opens).
bool detectAlertFinding(Finding &out);
void detectShowCard(const uint8_t addr[6]);  // the card for one finding (from the Detect list)
void detectCardDone();                      // the card was closed
void detectForgetMemory();                 // "met before" memory and ignore list: the wipe

// For the PC version and tests: pretend a device was heard.
void detectInject(DetectType t, Confidence c, const char *what, const char *why, bool wifi, int rssi);

extern const Page detectPage, alertCardPage, alertSetPage, homePage;

// ---- lock and privacy (lock.cpp) ----
bool lockActive();            // locked right now: only the lock screen shows
void lockNow();               // lock (if a PIN is set)
void lockScreenOff();         // the screen went off: lock if auto-lock is on
void lockService(uint32_t nowMs);
bool lockPinSet();
// The wipe after too many wrong PINs, or a duress PIN: forgets the Security
// log, the detector's memory and ignore list, and the paired iPhone.
void lockWipe(const char *why);
extern const Page lockPage, lockSetPage;
// Privacy mode: hardware addresses shown masked ("..:..:..:..:3F:A2" -> "XX:XX:XX:XX:XX:A2"),
// and names on the Detect pages hidden. Settings > privacy, or the lock page's settings.
bool privacyOn();
