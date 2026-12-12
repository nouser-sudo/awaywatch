// The detector's engine (see detect.h): background watch, signatures,
// verdicts, snooze and ignore, and the decision to alert.

#include <Preferences.h>
#include <new>  // std::nothrow
#include "detect.h"
#include "display.h"
#include "settings.h"
#include "scan_ble.h"
#include "scan_wifi.h"
#include "seclog.h"
#include "games.h"  // petNotify: Sprig gets nervous at an alert

namespace {

// ---- signatures --------------------------------------------------------------------
// Sources and caveats for every line are in docs/SIGNATURES.md.
enum SigKind : uint8_t {
  SIG_WIFI_SSID,    // WiFi network name starts with text
  SIG_WIFI_OUI,     // access point's hardware address starts with num (24-bit maker prefix)
  SIG_WIFI_BSSID,   // access point's hardware address is exactly text ("de:ad:be:ef:de:ad")
  SIG_BLE_COMPANY,  // Bluetooth manufacturer data from company num
  SIG_BLE_SVC,      // Bluetooth 16-bit service UUID num (in a service list or service data)
  SIG_BLE_NAME,     // Bluetooth name starts with text
  SIG_BLE_OUI,      // Bluetooth PUBLIC address starts with num (random addresses have no maker)
};
struct Sig {
  SigKind kind;
  uint32_t num;
  const char *text;
  DetectType type;
  Confidence conf;
  const char *what;
};
const Sig SIGS[] = {
#include "signatures.h"
};
constexpr int SIG_COUNT = sizeof SIGS / sizeof SIGS[0];

// ---- tuning ------------------------------------------------------------------------
constexpr uint32_t SNAPSHOT_MS = 2000;            // read the scanners this often
constexpr uint32_t NEARBY_MS = 120000;            // "nearby": heard in the last 2 minutes
constexpr uint32_t GAP_MS = 3UL * 60 * 1000;      // a break this long, then heard again: it came back
constexpr uint32_t FOLLOW_MS = 10UL * 60 * 1000;  // around this long without a break: following
constexpr uint32_t FOLLOW_SPAN_MS = 15UL * 60 * 1000;  // or came back, over at least this span
constexpr uint32_t REALERT_MS = 30UL * 60 * 1000; // the same device alerts again at most this often
constexpr uint32_t SPAM_WINDOW_MS = 60000;
constexpr int SPAM_COUNT = 6;                     // new ones of one type within a minute: a flood
constexpr uint32_t SAVER_ON_MS = 20000, SAVER_PERIOD_MS = 120000;  // battery saver: listen 20 s every 2 min
constexpr int MET_MAX = 96, IGNORE_MAX = 32;

struct Entry {
  Finding f;
  uint32_t segStartMs;  // start of the current stretch without a break
  uint32_t lastAlertMs; // when it last popped up (0: never)
  bool used;
};
Entry table[DETECT_MAX];
uint32_t changes = 0;

// "Met before": hashes of devices found on earlier boots, kept in flash.
struct Met {
  uint32_t hash;
  uint32_t boot;  // the boot it was first found in
};
Met met[MET_MAX];
int metCount = 0;
uint8_t ignored[IGNORE_MAX][6];
int ignoredCount = 0;
bool loaded = false, metDirty = false;
uint32_t metSavedMs = 0;
Preferences prefs;

uint32_t snoozeAllUntil = 0;
uint8_t alertAddr[6];
bool alertPending = false;

// Recent new findings per type, for spam floods.
uint32_t newTimes[DT_COUNT][SPAM_COUNT];
uint32_t spamAlertMs[DT_COUNT];

// Background watch.
bool holding = false;
uint32_t watchCycleMs = 0, lastSnapMs = 0;
BleInfo *bles = nullptr;
ApInfo *apsBuf = nullptr;

uint32_t hashAddr(const uint8_t a[6], bool wifi) {
  uint32_t h = wifi ? 2166136261u : 2166136261u ^ 0x5A;
  for (int i = 0; i < 6; i++) h = (h ^ a[i]) * 16777619u;
  return h ? h : 1;
}

void load() {
  if (loaded) return;
  loaded = true;
  if (!prefs.begin("detect", false)) return;
  size_t n = prefs.getBytesLength("met");
  if (n && n % sizeof(Met) == 0 && n <= sizeof met) {
    prefs.getBytes("met", met, n);
    metCount = n / sizeof(Met);
  }
  n = prefs.getBytesLength("ign");
  if (n && n % 6 == 0 && n <= sizeof ignored) {
    prefs.getBytes("ign", ignored, n);
    ignoredCount = n / 6;
  }
  snoozeAllUntil = 0;
}

void saveMet(uint32_t now) {
  if (!metDirty) return;
  prefs.putBytes("met", met, metCount * sizeof(Met));
  metDirty = false;
  metSavedMs = now;
}

// True if it was found on an earlier boot; remembers it either way.
bool metBefore(const uint8_t a[6], bool wifi) {
  uint32_t h = hashAddr(a, wifi);
  for (int i = 0; i < metCount; i++)
    if (met[i].hash == h) return met[i].boot != bootCount();
  if (metCount == MET_MAX) {  // full: forget the oldest
    memmove(met, met + 1, sizeof(Met) * (MET_MAX - 1));
    metCount--;
  }
  met[metCount++] = {h, bootCount()};
  metDirty = true;
  return false;
}

bool isIgnored(const uint8_t a[6]) {
  for (int i = 0; i < ignoredCount; i++)
    if (!memcmp(ignored[i], a, 6)) return true;
  return false;
}

bool startsWith(const char *s, const char *p) { return !strncasecmp(s, p, strlen(p)); }

uint32_t oui(const uint8_t a[6]) { return (uint32_t)a[0] << 16 | a[1] << 8 | a[2]; }
// A locally administered (made-up) address has no maker prefix.
bool universal(const uint8_t a[6]) { return !(a[0] & 0x02); }

bool parseMac(const char *s, uint8_t out[6]) {
  unsigned v[6];
  if (sscanf(s, "%x:%x:%x:%x:%x:%x", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) return false;
  for (int i = 0; i < 6; i++) out[i] = (uint8_t)v[i];
  return true;
}

// The strongest-confidence signature an access point matches, or -1.
int matchWifi(const ApInfo &a) {
  int best = -1;
  for (int i = 0; i < SIG_COUNT; i++) {
    const Sig &s = SIGS[i];
    bool hit = false;
    switch (s.kind) {
      case SIG_WIFI_SSID: hit = a.ssid[0] && startsWith(a.ssid, s.text); break;
      case SIG_WIFI_OUI: hit = universal(a.bssid) && oui(a.bssid) == s.num; break;
      case SIG_WIFI_BSSID: {
        uint8_t m[6];
        hit = parseMac(s.text, m) && !memcmp(m, a.bssid, 6);
        break;
      }
      default: break;
    }
    if (hit && (best < 0 || s.conf > SIGS[best].conf)) best = i;
  }
  return best;
}

int matchBle(const BleInfo &d) {
  int best = -1;
  for (int i = 0; i < SIG_COUNT; i++) {
    const Sig &s = SIGS[i];
    bool hit = false;
    switch (s.kind) {
      case SIG_BLE_COMPANY: hit = d.company == s.num; break;
      case SIG_BLE_SVC: hit = d.svc[0] == s.num || d.svc[1] == s.num || d.svc[2] == s.num; break;
      case SIG_BLE_NAME: hit = d.name[0] && startsWith(d.name, s.text); break;
      case SIG_BLE_OUI: hit = d.addrType == 0 && oui(d.addr) == s.num; break;
      default: break;
    }
    if (hit && (best < 0 || s.conf > SIGS[best].conf)) best = i;
  }
  return best;
}

void whyText(const Sig &s, char *out, size_t n) {
  switch (s.kind) {
    case SIG_WIFI_SSID: snprintf(out, n, "WiFi name %s...", s.text); break;
    case SIG_WIFI_OUI: snprintf(out, n, "WiFi maker %02X:%02X:%02X", (unsigned)(s.num >> 16), (unsigned)(s.num >> 8 & 0xFF), (unsigned)(s.num & 0xFF)); break;
    case SIG_WIFI_BSSID: snprintf(out, n, "WiFi address %s", s.text); break;
    case SIG_BLE_COMPANY: snprintf(out, n, "BT maker id 0x%04X", (unsigned)s.num); break;
    case SIG_BLE_SVC: snprintf(out, n, "BT service 0x%04X", (unsigned)s.num); break;
    case SIG_BLE_NAME: snprintf(out, n, "BT name %s...", s.text); break;
    case SIG_BLE_OUI: snprintf(out, n, "BT maker %02X:%02X:%02X", (unsigned)(s.num >> 16), (unsigned)(s.num >> 8 & 0xFF), (unsigned)(s.num & 0xFF)); break;
  }
}

Entry *find(const uint8_t a[6], bool wifi) {
  for (auto &e : table)
    if (e.used && e.f.wifi == wifi && !memcmp(e.f.addr, a, 6)) return &e;
  return nullptr;
}

Entry *slot(uint32_t now) {
  Entry *old = nullptr;
  for (auto &e : table) {
    if (!e.used) return &e;
    if (!old || e.f.lastMs < old->f.lastMs) old = &e;
  }
  return old;  // full: the one heard longest ago
}

bool nearby(const Finding &f, uint32_t now) { return (int32_t)(now - f.lastMs) < (int32_t)NEARBY_MS; }

bool spamming(DetectType t, uint32_t now) {
  int n = 0;
  for (uint32_t ms : newTimes[t])
    if (ms && now - ms < SPAM_WINDOW_MS) n++;
  return n >= SPAM_COUNT;
}

void noteNew(DetectType t, uint32_t now) {
  memmove(newTimes[t] + 1, newTimes[t], sizeof(uint32_t) * (SPAM_COUNT - 1));
  newTimes[t][0] = now ? now : 1;
}

void maybeAlert(Entry &e, uint32_t now, bool news, bool escalated);

void heard(const uint8_t a[6], bool wifi, int sigIdx, DetectType type, Confidence conf, const char *what,
           const char *why, const char *name, int rssi, uint32_t seenMs, uint32_t now) {
  if (isIgnored(a)) return;
  Entry *e = find(a, wifi);
  bool fresh = !e;
  if (fresh) {
    e = slot(now);
    memset(e, 0, sizeof *e);
    e->used = true;
    memcpy(e->f.addr, a, 6);
    e->f.wifi = wifi;
    e->f.type = type;
    e->f.conf = conf;
    strlcpy(e->f.what, what, sizeof e->f.what);
    strlcpy(e->f.why, why, sizeof e->f.why);
    e->f.firstMs = e->segStartMs = seenMs;
    e->f.verdict = metBefore(a, wifi) ? V_MET_BEFORE : V_NEW;
    noteNew(type, now);
    if (spamming(type, now)) e->f.verdict = V_SPAM;
    Serial.printf("[detect] %s: %s (%s, %s confidence), %d dBm, %s\n", verdictName(e->f.verdict), what, why,
                  confidenceName(conf), rssi, wifi ? "WiFi" : "Bluetooth");
    changes++;
  }
  bool back = false;
  if (!fresh && (int32_t)(seenMs - e->f.lastMs) > (int32_t)GAP_MS) {
    back = true;
    e->f.visits++;  // back after a break
    e->segStartMs = seenMs;
    changes++;
  }
  (void)sigIdx;
  if (name && name[0]) strlcpy(e->f.name, name, sizeof e->f.name);
  e->f.rssi = rssi;
  if ((int32_t)(seenMs - e->f.lastMs) > 0) e->f.lastMs = seenMs;
  // Following: around for a long stretch, or back again over a long span.
  bool escalated = false;
  if (e->f.verdict != V_FOLLOWING && e->f.verdict != V_SPAM &&
      (e->f.lastMs - e->segStartMs >= FOLLOW_MS || (e->f.visits >= 1 && e->f.lastMs - e->f.firstMs >= FOLLOW_SPAN_MS))) {
    e->f.verdict = V_FOLLOWING;
    escalated = true;
    changes++;
    Serial.printf("[detect] FOLLOWING: %s\n", e->f.what);
  }
  maybeAlert(*e, now, fresh || back || escalated, escalated);
}

void maybeAlert(Entry &e, uint32_t now, bool news, bool escalated) {
  Finding &f = e.f;
  f.alerting = detectPassesFilters(f) && nearby(f, now);
  if (!news || !f.alerting) return;
  // Back again after a break: alert again, but not more than every 30 minutes.
  if (!escalated && e.lastAlertMs && now - e.lastAlertMs < REALERT_MS) return;
  // Trackers pass by all day (other people's AirTags): only one that follows you alerts.
  if (f.type == DT_TRACKER && f.verdict != V_FOLLOWING) return;
  bool snoozed = (f.snoozeUntilMs && (int32_t)(f.snoozeUntilMs - now) > 0) ||
                 (snoozeAllUntil && (int32_t)(snoozeAllUntil - now) > 0);
  char addr[20];
  fmtAddr(addr, sizeof addr, f.addr);
  // A flood: one alert for the lot, at most once every 10 minutes.
  if (f.verdict == V_SPAM) {
    if (spamAlertMs[f.type] && now - spamAlertMs[f.type] < 600000) return;
    spamAlertMs[f.type] = now;
    secLogAdd(2, "detect", 0, "SPAM FLOOD: %d+ new \"%s\" in a minute. Someone is faking them.", SPAM_COUNT, f.what);
  } else {
    static const char *SEEN[] = {"first time", "met before", "FOLLOWING YOU", "spam"};
    secLogAdd(f.verdict == V_FOLLOWING || f.conf == CONF_HIGH ? 3 : 2, "detect", 0, "%s, %s (%s confidence: %s) %s",
              f.what, SEEN[f.verdict], confidenceName(f.conf), f.why, addr);
  }
  if (snoozed) return;
  e.lastAlertMs = now ? now : 1;
  f.alerts++;
  static const uint8_t AUTO[] = {0, 5, 10};
  uint8_t autoN = AUTO[min<uint8_t>(settings.autoSnoozeIdx, 2)];
  if (autoN && f.alerts >= autoN) {
    f.snoozeUntilMs = now + 3600000;  // it keeps coming back: quiet for an hour
    Serial.printf("[detect] auto-snoozed for 1 h after %lu alerts: %s\n", (unsigned long)f.alerts, f.what);
  }
  petNotify(PET_ALARM);
  memcpy(alertAddr, f.addr, 6);
  alertPending = true;
  if (settings.alertPopup && !lockActive() && currentPage() != &alertCardPage) alertOpen(&alertCardPage);
}

// Reads the scanners and matches everything against the signatures.
void snapshot(uint32_t now) {
  if (!bles) bles = new (std::nothrow) BleInfo[BLE_MAX_DEVICES];
  if (!apsBuf) apsBuf = new (std::nothrow) ApInfo[WIFI_MAX_APS];
  char why[40];
  if (bles) {
    int n = bleScanSnapshot(bles, BLE_MAX_DEVICES, 10000, false);
    for (int i = 0; i < n; i++) {
      const BleInfo &d = bles[i];
      if (d.ownPhone) continue;
      // Trackers: from the scanner's own recognition. Find My items next to their owner don't count.
      if (d.tracker != TRACKER_NONE && d.tracker != TRACKER_FINDMY) {
        snprintf(why, sizeof why, "BT %s", trackerName(d.tracker));
        heard(d.addr, false, -1, DT_TRACKER, d.tracker == TRACKER_FINDMY_SEPARATED ? CONF_HIGH : CONF_MED,
              trackerName(d.tracker), why, d.name, d.rssi, d.lastSeenMs, now);
        continue;
      }
      int s = matchBle(d);
      if (s < 0) continue;
      whyText(SIGS[s], why, sizeof why);
      heard(d.addr, false, s, SIGS[s].type, SIGS[s].conf, SIGS[s].what, why, d.name, d.rssi, d.lastSeenMs, now);
    }
  }
  if (apsBuf) {
    int n = wifiScanSnapshot(apsBuf, WIFI_MAX_APS, 30000, false);
    for (int i = 0; i < n; i++) {
      const ApInfo &a = apsBuf[i];
      int s = matchWifi(a);
      if (s < 0) continue;
      whyText(SIGS[s], why, sizeof why);
      heard(a.bssid, true, s, SIGS[s].type, SIGS[s].conf, SIGS[s].what, why, a.ssid, a.rssi, a.lastSeenMs, now);
    }
  }
  // Alerting state changes as things go quiet, or filters change.
  for (auto &e : table)
    if (e.used) {
      bool was = e.f.alerting;
      e.f.alerting = detectPassesFilters(e.f) && nearby(e.f, now);
      if (was != e.f.alerting) changes++;
    }
}

void hold(bool on) {
  if (on == holding) return;
  holding = on;
  if (on) {
    wifiScanAcquire();
    bleScanAcquire();
  } else {
    wifiScanRelease();
    bleScanRelease();
  }
}

bool saverCycle() { return onBattery() && settings.batterySaver; }

}  // namespace

// ---- names -------------------------------------------------------------------------

const char *detectTypeName(DetectType t) {
  static const char *N[] = {"Tracker", "ALPR camera", "Body camera", "Camera glasses", "Drone", "Skimmer module",
                            "Hacking gadget"};
  return t < DT_COUNT ? N[t] : "?";
}
const char *confidenceName(Confidence c) {
  static const char *N[] = {"low", "medium", "high"};
  return c <= CONF_HIGH ? N[c] : "?";
}
const char *verdictName(Verdict v) {
  static const char *N[] = {"NEW", "MET BEFORE", "FOLLOWING", "SPAM FLOOD"};
  return v <= V_SPAM ? N[v] : "?";
}
uint16_t verdictColor(Verdict v) {
  switch (v) {
    case V_NEW: return TFT_YELLOW;
    case V_MET_BEFORE: return TFT_SKYBLUE;
    case V_FOLLOWING: return TFT_RED;
    default: return TFT_MAGENTA;
  }
}

// ---- the service -------------------------------------------------------------------

void detectService(uint32_t now) {
  load();
  // Listen: always on USB power; with the battery saver, 20 s out of every 2 minutes.
  bool want = settings.bgWatch;
  if (want && saverCycle()) {
    if (now - watchCycleMs >= SAVER_PERIOD_MS) watchCycleMs = now;
    want = now - watchCycleMs < SAVER_ON_MS;
  }
  if (lockActive() && !settings.bgWatch) want = false;
  hold(want);
  if (now - lastSnapMs >= SNAPSHOT_MS) {
    lastSnapMs = now;
    if (bleScanRunning() || wifiScanRunning()) snapshot(now);
  }
  if (metDirty && now - metSavedMs > 300000) saveMet(now);  // at most every 5 minutes: spares the flash
}

bool detectWatching() { return holding; }

const char *detectWatchText() {
  static char buf[48];
  if (!settings.bgWatch) return "watch off (Alert settings)";
  if (!saverCycle()) return "watching";
  uint32_t now = millis(), in = now - watchCycleMs;
  if (in < SAVER_ON_MS) return "watching (battery saver)";
  snprintf(buf, sizeof buf, "battery saver: next look in %lus", (unsigned long)((SAVER_PERIOD_MS - in) / 1000));
  return buf;
}

int detectSnapshot(Finding *out, int max, bool activeOnly) {
  uint32_t now = millis();
  int n = 0;
  for (auto &e : table)
    if (e.used && n < max && (!activeOnly || nearby(e.f, now))) out[n++] = e.f;
  // newest heard first
  for (int i = 1; i < n; i++)
    for (int j = i; j > 0 && (int32_t)(out[j].lastMs - out[j - 1].lastMs) > 0; j--) {
      Finding t = out[j];
      out[j] = out[j - 1];
      out[j - 1] = t;
    }
  return n;
}

bool detectGet(const uint8_t a[6], Finding &out) {
  for (auto &e : table)
    if (e.used && !memcmp(e.f.addr, a, 6)) {
      out = e.f;
      return true;
    }
  return false;
}

uint32_t detectChanges() { return changes; }

int detectNearby(int *perType) {
  uint32_t now = millis();
  if (perType) memset(perType, 0, sizeof(int) * DT_COUNT);
  int n = 0;
  for (auto &e : table)
    if (e.used && nearby(e.f, now) && !(settings.typeOff >> e.f.type & 1)) {
      n++;
      if (perType) perType[e.f.type]++;
    }
  return n;
}

int detectAlertingNow() {
  uint32_t now = millis();
  int n = 0;
  for (auto &e : table)
    if (e.used && e.f.alerting && !(e.f.snoozeUntilMs && (int32_t)(e.f.snoozeUntilMs - now) > 0) &&
        !(e.f.type == DT_TRACKER && e.f.verdict != V_FOLLOWING))
      n++;
  return n;
}

bool detectPassesFilters(const Finding &f) {
  if (settings.typeOff >> f.type & 1) return false;
  static const Confidence MIN[] = {CONF_LOW, CONF_MED, CONF_HIGH};
  Confidence need = MIN[min<uint8_t>(settings.alertLevel, 2)];
  // A device that follows you counts one level higher.
  int c = f.conf + (f.verdict == V_FOLLOWING ? 1 : 0);
  return c >= need;
}

void detectSnooze(const uint8_t a[6], uint32_t ms) {
  for (auto &e : table)
    if (e.used && !memcmp(e.f.addr, a, 6)) e.f.snoozeUntilMs = ms ? millis() + ms : 0;
  changes++;
}

void detectIgnore(const uint8_t a[6]) {
  load();
  if (!isIgnored(a)) {
    if (ignoredCount == IGNORE_MAX) {
      memmove(ignored, ignored + 1, 6 * (IGNORE_MAX - 1));
      ignoredCount--;
    }
    memcpy(ignored[ignoredCount++], a, 6);
    prefs.putBytes("ign", ignored, ignoredCount * 6);
  }
  for (auto &e : table)
    if (e.used && !memcmp(e.f.addr, a, 6)) e.used = false;
  changes++;
}

int detectIgnoredCount() {
  load();
  return ignoredCount;
}

void detectClearIgnored() {
  load();
  ignoredCount = 0;
  prefs.remove("ign");
  changes++;
}

void detectSnoozeAll(uint32_t ms) {
  snoozeAllUntil = ms ? millis() + ms : 0;
  if (snoozeAllUntil == 0 && ms) snoozeAllUntil = 1;
  changes++;
}

uint32_t detectSnoozeAllLeftMs() {
  if (!snoozeAllUntil) return 0;
  int32_t left = (int32_t)(snoozeAllUntil - millis());
  if (left <= 0) {
    snoozeAllUntil = 0;
    return 0;
  }
  return (uint32_t)left;
}

bool detectAlertFinding(Finding &out) { return alertPending && detectGet(alertAddr, out); }

void detectForgetMemory() {
  load();
  metCount = 0;
  ignoredCount = 0;
  prefs.clear();
  for (auto &e : table) e.used = false;
  alertPending = false;
  changes++;
}

void detectInject(DetectType t, Confidence c, const char *what, const char *why, bool wifi, int rssi) {
  uint8_t a[6];
  for (auto &b : a) b = (uint8_t)esp_random();
  a[0] = (a[0] & 0xFC) | 0x02;  // a made-up (locally administered) address
  uint32_t now = millis();
  heard(a, wifi, -1, t, c, what, why, "", rssi, now, now);
}

void detectShowCard(const uint8_t a[6]) {
  memcpy(alertAddr, a, 6);
  alertPending = true;
  openPage(&alertCardPage);
}
void detectCardDone() { alertPending = false; }
