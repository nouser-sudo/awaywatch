// PC version: the Arduino WiFi calls (pc/shim/WiFi.h) answered by Windows'
// WiFi (Native WiFi, wlanapi). Scans see 2.4, 5 and 6 GHz.
//
// Scans are real: while a page holds the scanner, the PC version asks Windows
// for a fresh scan (WlanScan) every few seconds, as the board scans. Windows
// only keeps a list it refreshes on its own scans, which on a strong
// connection can hold just the connected network for minutes. Fake hotspots
// asks for confirmation on screen, as on the board.
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <wlanapi.h>
#include <iphlpapi.h>
#include <WiFi.h>
#include <atomic>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "pc.h"
#include "screen_pc.h"
#include "wifi_pc.h"
#include "sniff.h"  // BeaconSecurity

WiFiClass WiFi;

namespace {

struct Bss {
  wifi_ap_record_t rec;
  uint64_t heardFt = 0;  // Windows' host timestamp (FILETIME) of the last beacon or probe response
  uint32_t freqMhz = 0;
  uint8_t centerCh = 0, widthMhz = 20;  // the channels it really covers (from the operation elements)
};

// How wide the access point's channel is, from its beacon:
//   HT operation (61): 40 MHz above or below the primary channel
//   VHT operation (192): 80 or 160 MHz around a centre channel (5 GHz)
//   HE operation (255, extension 36) with 6 GHz information: 20-160 MHz (6 GHz)
void fillWidth(Bss &b, const uint8_t *ie, size_t n) {
  uint8_t primary = b.rec.primary;
  b.centerCh = primary;
  b.widthMhz = 20;
  for (size_t i = 0; i + 2 <= n;) {
    uint8_t id = ie[i], len = ie[i + 1];
    if (i + 2 + len > n) break;
    const uint8_t *e = ie + i + 2;
    if (id == 61 && len >= 2 && (e[1] & 0x04) && b.widthMhz < 40) {
      uint8_t off = e[1] & 0x03;  // 1: secondary channel above, 3: below
      if (off == 1 || off == 3) {
        b.widthMhz = 40;
        b.centerCh = (uint8_t)(off == 1 ? primary + 2 : primary - 2);
        b.rec.second = off == 1 ? WIFI_SECOND_CHAN_ABOVE : WIFI_SECOND_CHAN_BELOW;
      }
    }
    if (id == 192 && len >= 3 && e[0] >= 1 && b.rec.band == 5) {
      uint8_t s0 = e[1], s1 = e[2];
      if (e[0] == 2 || (s1 && abs(s1 - s0) == 8)) {
        b.widthMhz = 160;
        b.centerCh = e[0] == 2 ? s0 : s1;
      } else {
        b.widthMhz = 80;  // 80, or 80+80 (drawn as its first 80)
        b.centerCh = s0;
      }
    }
    if (id == 255 && len >= 7 && e[0] == 36 && b.rec.band == 6) {
      uint32_t params = e[1] | (e[2] << 8) | ((uint32_t)e[3] << 16);
      size_t at = 7 + ((params & (1u << 14)) ? 3 : 0) + ((params & (1u << 15)) ? 1 : 0);
      if ((params & (1u << 17)) && at + 4 <= len) {
        static const uint8_t W[4] = {20, 40, 80, 160};
        uint8_t w = W[e[at + 1] & 0x03], s0 = e[at + 2], s1 = e[at + 3];
        b.widthMhz = w;
        b.centerCh = (w == 160 && s1) ? s1 : s0;
      }
    }
    i += 2 + len;
  }
  if (!b.centerCh) b.centerCh = primary;
}

std::mutex mtx;
HANDLE client = nullptr;
GUID iface = {};
bool haveIface = false;
std::atomic<uint32_t> windowsScans{0};  // scan-complete notifications from Windows (any scan, ours or its own)
std::string fakeFile;
std::vector<Bss> fakeList;
// Each WlanScan takes the adapter off its channel for a moment, so the PC's own
// connection stutters: scan every 12 s, and every 4 s only while a page focuses
// one network (Finder, Signal walker).
constexpr uint32_t SCAN_SLOW_MS = 12000, SCAN_FAST_MS = 4000;
constexpr uint32_t SCAN_WAIT_MS = 6000;  // a scan Windows never reports done ends after this
constexpr uint32_t SCAN_MIN_MS = 1000;   // a "done" sooner than this belongs to an earlier scan
std::atomic<bool> fastScans{false};
uint32_t lastAskMs = 0, askScans = 0;
bool sweepAsked = false;  // this sweep has asked Windows (or reads a fake list)
bool askRefused = false;  // Windows refused this sweep's scan
uint32_t fakeSeed = 0x5eed1234;  // fake lists wobble the same way every run (repeatable snapshots)

// The results of the last scanNetworks() (what WiFi.SSID(i) etc. read).
std::vector<Bss> results;
std::vector<uint32_t> resultAge;
int16_t scanState = -2;  // >= 0: results ready; -1 running; -2 none
uint32_t scanStartMs = 0;
std::string scanSsid;  // a named scan (fake-hotspot test): only answers for this name count
std::map<std::string, uint64_t> reported;  // BSSID+band -> host timestamp already handed to the firmware

void CALLBACK onNotify(PWLAN_NOTIFICATION_DATA d, PVOID) {
  if (d->NotificationSource == WLAN_NOTIFICATION_SOURCE_ACM &&
      (d->NotificationCode == wlan_notification_acm_scan_complete ||
       d->NotificationCode == wlan_notification_acm_scan_fail))  // not scan_list_refresh: it can trail an older scan
    windowsScans++;
}

bool openWlan() {
  if (client) return haveIface;
  DWORD ver;
  if (WlanOpenHandle(2, nullptr, &ver, &client) != ERROR_SUCCESS) {
    client = nullptr;
    screenPcNotice("WiFi: Windows' WiFi service isn't running");
    return false;
  }
  PWLAN_INTERFACE_INFO_LIST list = nullptr;
  if (WlanEnumInterfaces(client, nullptr, &list) == ERROR_SUCCESS && list->dwNumberOfItems > 0) {
    DWORD pick = 0;
    for (DWORD i = 0; i < list->dwNumberOfItems; i++)
      if (list->InterfaceInfo[i].isState == wlan_interface_state_connected) pick = i;
    iface = list->InterfaceInfo[pick].InterfaceGuid;
    haveIface = true;
  }
  if (list) WlanFreeMemory(list);
  if (!haveIface) screenPcNotice("WiFi: this PC has no WiFi adapter");
  DWORD prev;
  WlanRegisterNotification(client, WLAN_NOTIFICATION_SOURCE_ACM, TRUE, onNotify, nullptr, nullptr, &prev);
  return haveIface;
}

uint8_t bandOf(uint32_t mhz) { return mhz < 3000 ? 2 : mhz < 5925 ? 5 : 6; }
uint8_t channelOf(uint32_t mhz) {
  if (mhz == 2484) return 14;
  if (mhz >= 2412 && mhz < 2484) return (uint8_t)((mhz - 2407) / 5);
  if (mhz == 5935) return 2;  // 6 GHz channel 2
  if (mhz > 5950 && mhz <= 7125) return (uint8_t)((mhz - 5950) / 5);
  if (mhz >= 4910 && mhz <= 5895) return (uint8_t)((mhz - 5000) / 5);
  return 0;
}

wifi_cipher_type_t cipherOf(const uint8_t *s, bool wpaOui) {
  static const uint8_t RSN[3] = {0x00, 0x0F, 0xAC}, WPA[3] = {0x00, 0x50, 0xF2};
  if (memcmp(s, wpaOui ? WPA : RSN, 3)) return WIFI_CIPHER_TYPE_UNKNOWN;
  switch (s[3]) {
    case 0: return WIFI_CIPHER_TYPE_NONE;
    case 1: return WIFI_CIPHER_TYPE_WEP40;
    case 2: return WIFI_CIPHER_TYPE_TKIP;
    case 4: return WIFI_CIPHER_TYPE_CCMP;
    case 5: return WIFI_CIPHER_TYPE_WEP104;
    case 6: return WIFI_CIPHER_TYPE_AES_CMAC128;
    case 8: return WIFI_CIPHER_TYPE_GCMP;
    case 9: return WIFI_CIPHER_TYPE_GCMP256;
    default: return WIFI_CIPHER_TYPE_UNKNOWN;
  }
}

// RSN (48) or WPA (vendor 00:50:F2:01) element body: version, group cipher,
// pairwise ciphers, key management. Ciphers and AKMs as the ESP32's scan reports them.
struct SecInfo {
  bool present = false, psk = false, sae = false, enterprise = false, owe = false;
  bool capsKnown = false, mfpCapable = false, mfpRequired = false;
  wifi_cipher_type_t group = WIFI_CIPHER_TYPE_NONE, pairwise = WIFI_CIPHER_TYPE_NONE;
};
SecInfo parseSecurity(const uint8_t *b, int len, bool wpa) {
  SecInfo s;
  if (len < 2) return s;
  s.present = true;
  int i = 2;  // version
  if (i + 4 <= len) s.group = cipherOf(b + i, wpa), i += 4;
  if (i + 2 <= len) {
    int n = b[i] | (b[i + 1] << 8);
    i += 2;
    bool tkip = false, ccmp = false;
    for (int k = 0; k < n && i + 4 <= len; k++, i += 4) {
      wifi_cipher_type_t c = cipherOf(b + i, wpa);
      tkip |= c == WIFI_CIPHER_TYPE_TKIP;
      ccmp |= c == WIFI_CIPHER_TYPE_CCMP;
      if (k == 0) s.pairwise = c;
    }
    if (tkip && ccmp) s.pairwise = WIFI_CIPHER_TYPE_TKIP_CCMP;
  }
  if (i + 2 <= len) {
    int n = b[i] | (b[i + 1] << 8);
    i += 2;
    for (int k = 0; k < n && i + 4 <= len; k++, i += 4) {
      uint8_t t = b[i + 3];
      if (wpa) {
        if (t == 1) s.enterprise = true;
        if (t == 2) s.psk = true;
      } else {
        if (t == 1 || t == 3 || t == 5 || t == 11 || t == 12 || t == 13) s.enterprise = true;
        if (t == 2 || t == 4 || t == 6) s.psk = true;
        if (t == 8 || t == 9 || t == 24 || t == 25) s.sae = true;
        if (t == 18) s.owe = true;
      }
    }
  }
  if (!wpa && i + 2 <= len) {  // RSN capabilities: frame protection (802.11w)
    uint16_t c = b[i] | (b[i + 1] << 8);
    s.capsKnown = true;
    s.mfpRequired = c & 0x40;
    s.mfpCapable = c & 0x80;
  }
  return s;
}

// The RSN details of each access point's last beacon, for My network's
// frame-protection check (the board listens to beacons for these: sniff.cpp).
std::mutex secMtx;
std::map<std::string, BeaconSecurity> beaconSec;
void noteBeaconSecurity(const uint8_t bssid[6], const SecInfo &rsn) {
  BeaconSecurity s = {};
  memcpy(s.bssid, bssid, 6);
  s.lastMs = millis();
  s.rsn = rsn.present;
  s.psk = rsn.psk;
  s.sae = rsn.sae;
  s.enterprise = rsn.enterprise;
  s.owe = rsn.owe;
  s.capsKnown = rsn.capsKnown;
  s.mfpCapable = rsn.mfpCapable;
  s.mfpRequired = rsn.mfpRequired;
  std::lock_guard<std::mutex> l(secMtx);
  beaconSec[std::string((const char *)bssid, 6)] = s;
}

void fillSecurity(wifi_ap_record_t &r, const uint8_t *ie, size_t n, uint16_t caps) {
  SecInfo rsn, wpa;
  r.wps = false;
  for (size_t i = 0; i + 2 <= n;) {
    uint8_t id = ie[i], len = ie[i + 1];
    if (i + 2 + len > n) break;
    const uint8_t *b = ie + i + 2;
    if (id == 48) rsn = parseSecurity(b, len, false);
    if (id == 221 && len >= 4 && b[0] == 0x00 && b[1] == 0x50 && b[2] == 0xF2) {
      if (b[3] == 1) wpa = parseSecurity(b + 4, len - 4, true);
      if (b[3] == 4) r.wps = true;
    }
    i += 2 + len;
  }
  noteBeaconSecurity(r.bssid, rsn);
  r.group_cipher = WIFI_CIPHER_TYPE_NONE;
  r.pairwise_cipher = WIFI_CIPHER_TYPE_NONE;
  if (rsn.present) {
    r.group_cipher = rsn.group;
    r.pairwise_cipher = rsn.pairwise;
    if (rsn.enterprise) r.authmode = WIFI_AUTH_WPA2_ENTERPRISE;
    else if (rsn.sae && rsn.psk) r.authmode = WIFI_AUTH_WPA2_WPA3_PSK;
    else if (rsn.sae) r.authmode = WIFI_AUTH_WPA3_PSK;
    else if (rsn.psk && wpa.present) r.authmode = WIFI_AUTH_WPA_WPA2_PSK;
    else if (rsn.psk) r.authmode = WIFI_AUTH_WPA2_PSK;
    else r.authmode = WIFI_AUTH_OPEN;  // OWE ("enhanced open"): no password, though encrypted
  } else if (wpa.present) {
    r.group_cipher = wpa.group;
    r.pairwise_cipher = wpa.pairwise;
    r.authmode = wpa.enterprise ? WIFI_AUTH_WPA2_ENTERPRISE : WIFI_AUTH_WPA_PSK;
  } else if (caps & 0x0010) {  // privacy bit, no WPA: WEP
    r.authmode = WIFI_AUTH_WEP;
    r.pairwise_cipher = r.group_cipher = WIFI_CIPHER_TYPE_WEP40;
  } else {
    r.authmode = WIFI_AUTH_OPEN;
  }
}

// Windows' time in 100 ns steps (its scan timestamps). Fake lists count from
// millis() instead, so a --virtual-clock run gets the same "heard" times each run.
uint64_t nowFt() {
  if (!fakeFile.empty()) return (uint64_t)millis() * 10000 + 1;
  FILETIME ft;
  GetSystemTimeAsFileTime(&ft);
  return ((uint64_t)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
}

wifi_auth_mode_t authFromName(const std::string &s) {
  static const char *N[] = {"open", "WEP", "WPA", "WPA2", "WPA/WPA2", "WPA2-Enterprise", "WPA3", "WPA2/WPA3", "WAPI"};
  for (int i = 0; i < 9; i++)
    if (!_stricmp(s.c_str(), N[i])) return (wifi_auth_mode_t)i;
  return WIFI_AUTH_WPA2_PSK;
}

// --fake-wifi FILE: one access point per line,
//   aa:bb:cc:dd:ee:ff|name|rssi|MHz|auth|wps(0/1)
// all "heard" again on every poll (with the signal wobbling a little), for repeatable tests.
void loadFake() {
  fakeList.clear();
  FILE *f = fopen(fakeFile.c_str(), "r");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof line, f)) {
    if (line[0] == '#' || line[0] == '\n' || line[0] == '\r') continue;
    std::vector<std::string> p;
    std::string cur;
    for (char *c = line; *c && *c != '\n' && *c != '\r'; c++) {
      if (*c == '|') p.push_back(cur), cur.clear();
      else cur += *c;
    }
    p.push_back(cur);
    if (p.size() < 5) continue;
    Bss b = {};
    unsigned m[6];
    if (sscanf(p[0].c_str(), "%x:%x:%x:%x:%x:%x", &m[0], &m[1], &m[2], &m[3], &m[4], &m[5]) != 6) continue;
    for (int i = 0; i < 6; i++) b.rec.bssid[i] = (uint8_t)m[i];
    strlcpy((char *)b.rec.ssid, p[1].c_str(), sizeof b.rec.ssid);
    b.rec.rssi = (int8_t)atoi(p[2].c_str());
    b.freqMhz = (uint32_t)atoi(p[3].c_str());
    b.rec.primary = channelOf(b.freqMhz);
    b.rec.band = bandOf(b.freqMhz);
    b.rec.authmode = authFromName(p[4]);
    b.rec.pairwise_cipher = b.rec.group_cipher = b.rec.authmode == WIFI_AUTH_OPEN ? WIFI_CIPHER_TYPE_NONE
                                                                                  : WIFI_CIPHER_TYPE_CCMP;
    b.rec.wps = p.size() > 5 && p[5] == "1";
    // optional 7th and 8th fields: width in MHz and centre channel (default 20 MHz on its own channel)
    b.widthMhz = p.size() > 6 ? (uint8_t)atoi(p[6].c_str()) : 20;
    b.centerCh = p.size() > 7 ? (uint8_t)atoi(p[7].c_str()) : b.rec.primary;
    if (!b.widthMhz) b.widthMhz = 20;
    fakeList.push_back(b);
  }
  fclose(f);
}

// Everything Windows has heard (or the fake list). false: no list (and why is on the status line).
bool readBssList(std::vector<Bss> &out, const char *onlySsid) {
  out.clear();
  if (!fakeFile.empty()) {
    if (fakeList.empty()) loadFake();
    uint64_t t = nowFt();
    for (Bss b : fakeList) {
      if (onlySsid && strcmp((const char *)b.rec.ssid, onlySsid)) continue;
      fakeSeed = fakeSeed * 1664525u + 1013904223u;  // fixed-seed wobble: the same every run
      b.rec.rssi = (int8_t)(b.rec.rssi + (int)((fakeSeed >> 16) % 5) - 2);
      b.heardFt = t;
      out.push_back(b);
    }
    return true;
  }
  if (!openWlan()) return false;
  PWLAN_BSS_LIST list = nullptr;
  DWORD r = WlanGetNetworkBssList(client, &iface, nullptr, dot11_BSS_type_any, FALSE, nullptr, &list);
  if (r == ERROR_ACCESS_DENIED) {
    screenPcNotice(
        "WiFi: Windows needs Location on. Settings > Privacy & security > Location: turn on Location services "
        "and 'Let desktop apps access your location'");
    return false;
  }
  if (r != ERROR_SUCCESS || !list) {
    screenPcNotice("WiFi: Windows gave no list of networks (error " + std::to_string(r) + ")");
    return false;
  }
  screenPcClearNotice("WiFi:");  // a WiFi problem is over; other notices stay
  for (DWORD i = 0; i < list->dwNumberOfItems; i++) {
    const WLAN_BSS_ENTRY &e = list->wlanBssEntries[i];
    Bss b = {};
    memcpy(b.rec.bssid, e.dot11Bssid, 6);
    size_t n = std::min<size_t>(e.dot11Ssid.uSSIDLength, 32);
    memcpy(b.rec.ssid, e.dot11Ssid.ucSSID, n);
    b.rec.ssid[n] = 0;
    if (onlySsid && strcmp((const char *)b.rec.ssid, onlySsid)) continue;
    b.rec.rssi = (int8_t)std::max<long>(-127, std::min<long>(0, e.lRssi));
    b.freqMhz = e.ulChCenterFrequency / 1000;
    b.rec.primary = channelOf(b.freqMhz);
    b.rec.band = bandOf(b.freqMhz);
    b.heardFt = e.ullHostTimestamp;
    fillSecurity(b.rec, (const uint8_t *)&e + e.ulIeOffset, e.ulIeSize, e.usCapabilityInformation);
    fillWidth(b, (const uint8_t *)&e + e.ulIeOffset, e.ulIeSize);
    out.push_back(b);
  }
  WlanFreeMemory(list);
  return true;
}

std::string keyOf(const Bss &b) {
  return std::string((const char *)b.rec.bssid, 6) + (char)b.rec.band;
}

// Asks Windows for a fresh scan of every band it supports (about 4 s), once per
// sweep and at most every SCAN_EVERY_MS. A named scan (Fake hotspots) asks for that name.
void maybeAskWindows(const char *ssid) {
  if (sweepAsked) return;
  if (!fakeFile.empty() || !openWlan()) {
    sweepAsked = true;
    return;
  }
  if (lastAskMs && millis() - lastAskMs < (fastScans ? SCAN_FAST_MS : SCAN_SLOW_MS)) return;
  sweepAsked = true;
  askRefused = false;
  askScans = windowsScans;
  DOT11_SSID s = {};
  if (ssid) {
    s.uSSIDLength = (ULONG)std::min<size_t>(strlen(ssid), 32);
    memcpy(s.ucSSID, ssid, s.uSSIDLength);
  }
  DWORD r = WlanScan(client, &iface, ssid ? &s : nullptr, nullptr, nullptr);
  lastAskMs = millis() ? millis() : 1;
  if (r != ERROR_SUCCESS) {
    askRefused = true;
    Serial.printf("[pc] Windows refused a WiFi scan (error %lu)%s\n", r, ssid ? ": the test fails" : ": using its last list");
  }
}

const Bss *at(uint8_t i) { return i < results.size() ? &results[i] : nullptr; }

}  // namespace

void wifiPcSetFake(const char *file) { fakeFile = file ? file : ""; }
void wifiPcFastScans(bool on) { fastScans = on; }
uint32_t wifiPcWindowsScans() { return windowsScans; }

// ---------------- WiFiClass ----------------

bool WiFiClass::mode(wifi_mode_t) { return true; }
wifi_mode_t WiFiClass::getMode() { return WIFI_STA; }
wl_status_t WiFiClass::begin(const char *, const char *) { return status(); }
bool WiFiClass::disconnect(bool, bool) { return true; }

int16_t WiFiClass::scanNetworks(bool async, bool, bool, uint32_t, uint8_t, const char *ssid, const uint8_t *) {
  std::lock_guard<std::mutex> l(mtx);
  if (ssid && !*ssid) ssid = nullptr;
  scanSsid = ssid ? ssid : "";
  sweepAsked = false;
  if (ssid) lastAskMs = 0;  // the test needs its own answer now
  maybeAskWindows(ssid);
  scanStartMs = millis();
  scanState = -1;
  results.clear();
  if (!async) {
    mtx.unlock();
    while (scanComplete() == WIFI_SCAN_RUNNING) delay(50);
    mtx.lock();
    return scanState;
  }
  return WIFI_SCAN_RUNNING;
}

// A sweep finishes when Windows says its scan is done (or after 6 s, with what
// changed). Only access points heard since the last report are handed over,
// so the firmware stamps them as heard now; the first report also carries
// older ones, with their real age (wifiPcAgeMs). Fake lists answer at once.
int16_t WiFiClass::scanComplete() {
  std::lock_guard<std::mutex> l(mtx);
  if (scanState != -1) return scanState;
  uint32_t waited = millis() - scanStartMs;
  bool named = !scanSsid.empty();
  bool fake = !fakeFile.empty();
  if (!fake) {
    maybeAskWindows(named ? scanSsid.c_str() : nullptr);
    if (!sweepAsked) return WIFI_SCAN_RUNNING;  // the last scan was too recent
    if (named && askRefused) {  // a test that never asked must not read as "nothing answered"
      scanState = WIFI_SCAN_FAILED;
      return scanState;
    }
    uint32_t since = millis() - lastAskMs;
    if (!askRefused && since < SCAN_WAIT_MS && (since < SCAN_MIN_MS || windowsScans == askScans))
      return WIFI_SCAN_RUNNING;
  }
  if (fake && waited < 1500u) return WIFI_SCAN_RUNNING;
  std::vector<Bss> all;
  if (!readBssList(all, named ? scanSsid.c_str() : nullptr)) {
    scanState = WIFI_SCAN_FAILED;
    return scanState;
  }
  uint64_t t = nowFt();
  results.clear();
  resultAge.clear();
  for (const Bss &b : all) {
    std::string k = keyOf(b);
    auto it = reported.find(k);
    if (!named && it != reported.end() && it->second == b.heardFt) continue;  // nothing new from this one
    uint64_t ageMs = t > b.heardFt ? (t - b.heardFt) / 10000 : 0;
    if (named && ageMs > waited + 1000) continue;  // only answers to this test's own request
    reported[k] = b.heardFt;
    results.push_back(b);
    resultAge.push_back((uint32_t)std::min<uint64_t>(ageMs, 3600000));
    if (results.size() >= 255) break;
  }
  scanState = (int16_t)results.size();
  return scanState;
}

void WiFiClass::scanDelete() {
  std::lock_guard<std::mutex> l(mtx);
  results.clear();
  resultAge.clear();
  scanState = -2;
}

String WiFiClass::SSID(uint8_t i) { const Bss *b = at(i); return b ? String((const char *)b->rec.ssid) : String(); }
uint8_t *WiFiClass::BSSID(uint8_t i) {
  static uint8_t none[6];
  return i < results.size() ? results[i].rec.bssid : none;
}
int32_t WiFiClass::RSSI(uint8_t i) { const Bss *b = at(i); return b ? b->rec.rssi : 0; }
int32_t WiFiClass::channel(uint8_t i) { const Bss *b = at(i); return b ? b->rec.primary : 0; }
uint8_t WiFiClass::band(uint8_t i) { const Bss *b = at(i); return b ? b->rec.band : 2; }
void *WiFiClass::getScanInfoByIndex(int i) { return i >= 0 && i < (int)results.size() ? &results[i].rec : nullptr; }
uint32_t wifiPcAgeMs(uint8_t i) { return i < resultAge.size() ? resultAge[i] : 0; }
uint8_t wifiPcCenterChannel(uint8_t i) { const Bss *b = at(i); return b ? b->centerCh : 0; }
uint8_t wifiPcWidthMhz(uint8_t i) { const Bss *b = at(i); return b ? b->widthMhz : 20; }

// ---------------- the PC's own connection ----------------

namespace {
struct Conn {
  bool up = false;
  std::string ssid;
  uint8_t bssid[6] = {};
  int8_t rssi = 0;
  uint8_t channel = 0, band = 0;
  uint32_t atMs = 0;
};
Conn conn;

Conn connection() {  // a copy: the global changes under the lock
  std::lock_guard<std::mutex> l(mtx);
  if (conn.atMs && millis() - conn.atMs < 1000) return conn;
  conn = Conn();
  conn.atMs = millis() ? millis() : 1;
  if (!fakeFile.empty()) {
    if (fakeList.empty()) loadFake();
    if (!fakeList.empty()) {  // the first fake network is "the PC's"
      const Bss &b = fakeList[0];
      conn.up = true;
      conn.ssid = (const char *)b.rec.ssid;
      memcpy(conn.bssid, b.rec.bssid, 6);
      conn.rssi = b.rec.rssi;
      conn.channel = b.rec.primary;
      conn.band = b.rec.band;
    }
    return conn;
  }
  if (!openWlan()) return conn;
  DWORD size = 0;
  PWLAN_CONNECTION_ATTRIBUTES a = nullptr;
  if (WlanQueryInterface(client, &iface, wlan_intf_opcode_current_connection, nullptr, &size, (PVOID *)&a,
                         nullptr) == ERROR_SUCCESS &&
      a) {
    if (a->isState == wlan_interface_state_connected) {
      conn.up = true;
      const DOT11_SSID &s = a->wlanAssociationAttributes.dot11Ssid;
      conn.ssid.assign((const char *)s.ucSSID, std::min<size_t>(s.uSSIDLength, 32));
      memcpy(conn.bssid, a->wlanAssociationAttributes.dot11Bssid, 6);
    }
    WlanFreeMemory(a);
  }
  if (!conn.up) return conn;
  PVOID v = nullptr;
  if (WlanQueryInterface(client, &iface, wlan_intf_opcode_rssi, nullptr, &size, &v, nullptr) == ERROR_SUCCESS && v) {
    conn.rssi = (int8_t)*(LONG *)v;  // live: needs no scan
    WlanFreeMemory(v);
  }
  if (WlanQueryInterface(client, &iface, wlan_intf_opcode_channel_number, nullptr, &size, &v, nullptr) ==
          ERROR_SUCCESS &&
      v) {
    conn.channel = (uint8_t)*(ULONG *)v;
    WlanFreeMemory(v);
  }
  // The band: from the connected access point's entry in Windows' list.
  PWLAN_BSS_LIST list = nullptr;
  if (WlanGetNetworkBssList(client, &iface, nullptr, dot11_BSS_type_any, FALSE, nullptr, &list) == ERROR_SUCCESS &&
      list) {
    for (DWORD i = 0; i < list->dwNumberOfItems; i++)
      if (!memcmp(list->wlanBssEntries[i].dot11Bssid, conn.bssid, 6))
        conn.band = bandOf(list->wlanBssEntries[i].ulChCenterFrequency / 1000);
    WlanFreeMemory(list);
  }
  if (!conn.band) conn.band = conn.channel <= 14 ? 2 : 5;
  return conn;
}

// The WiFi adapter's IPv4 settings (address, mask, gateway, DNS).
struct IpInfo {
  IPAddress ip, mask, gw, dns;
  uint8_t mac[6] = {};
};
IpInfo ipInfo() {  // cached for a second: Network info asks four times per draw
  static IpInfo cache;
  static uint32_t cacheMs = 0;
  if (cacheMs && millis() - cacheMs < 1000) return cache;
  cacheMs = millis() ? millis() : 1;
  IpInfo &r = cache;
  r = IpInfo();
  ULONG size = 32 * 1024;
  std::vector<uint8_t> buf(size);
  auto *a = (IP_ADAPTER_ADDRESSES *)buf.data();
  if (GetAdaptersAddresses(AF_INET, GAA_FLAG_INCLUDE_GATEWAYS, nullptr, a, &size) != NO_ERROR) return r;
  for (; a; a = a->Next) {
    if (a->IfType != IF_TYPE_IEEE80211 || a->OperStatus != IfOperStatusUp) continue;
    memcpy(r.mac, a->PhysicalAddress, std::min<ULONG>(6, a->PhysicalAddressLength));
    if (a->FirstUnicastAddress) {
      auto *sin = (sockaddr_in *)a->FirstUnicastAddress->Address.lpSockaddr;
      r.ip = IPAddress(sin->sin_addr.s_addr);
      uint8_t bits = a->FirstUnicastAddress->OnLinkPrefixLength;
      uint32_t m = bits ? htonl(0xFFFFFFFFu << (32 - bits)) : 0;
      r.mask = IPAddress(m);
    }
    if (a->FirstGatewayAddress) r.gw = IPAddress(((sockaddr_in *)a->FirstGatewayAddress->Address.lpSockaddr)->sin_addr.s_addr);
    if (a->FirstDnsServerAddress)
      r.dns = IPAddress(((sockaddr_in *)a->FirstDnsServerAddress->Address.lpSockaddr)->sin_addr.s_addr);
    break;
  }
  return r;
}
}  // namespace

wl_status_t WiFiClass::status() { return connection().up ? WL_CONNECTED : WL_DISCONNECTED; }
String WiFiClass::SSID() { return String(connection().ssid); }
int8_t WiFiClass::RSSI() { return connection().rssi; }
int32_t WiFiClass::channel() { return connection().channel; }
uint8_t WiFiClass::band() { return connection().band; }
IPAddress WiFiClass::localIP() { return ipInfo().ip; }
IPAddress WiFiClass::gatewayIP() { return ipInfo().gw; }
IPAddress WiFiClass::subnetMask() { return ipInfo().mask; }
IPAddress WiFiClass::dnsIP(uint8_t) { return ipInfo().dns; }
String WiFiClass::macAddress() {
  IpInfo r = ipInfo();
  char s[18];
  snprintf(s, sizeof s, "%02X:%02X:%02X:%02X:%02X:%02X", r.mac[0], r.mac[1], r.mac[2], r.mac[3], r.mac[4], r.mac[5]);
  return String(s);
}
int WiFiClass::hostByName(const char *host, IPAddress &out) {
  addrinfo hints = {}, *res = nullptr;
  hints.ai_family = AF_INET;
  if (getaddrinfo(host, nullptr, &hints, &res) != 0 || !res) return 0;
  out = IPAddress(((sockaddr_in *)res->ai_addr)->sin_addr.s_addr);
  freeaddrinfo(res);
  return 1;
}

// ---------------- promiscuous mode: not on Windows ----------------

esp_err_t esp_wifi_set_promiscuous(bool en) { return en ? ESP_FAIL : ESP_OK; }
esp_err_t esp_wifi_set_promiscuous_rx_cb(wifi_promiscuous_cb_t) { return ESP_OK; }
esp_err_t esp_wifi_set_promiscuous_filter(const wifi_promiscuous_filter_t *) { return ESP_OK; }
esp_err_t esp_wifi_set_channel(uint8_t, wifi_second_chan_t) { return ESP_FAIL; }

// My network's frame-protection check: the RSN details of an access point's
// last beacon, as Windows passed it on (sniff.cpp's sniffBeaconSecurity on the PC).
bool wifiPcBeaconSecurity(const uint8_t bssid[6], BeaconSecurity &out) {
  std::lock_guard<std::mutex> l(secMtx);
  auto it = beaconSec.find(std::string((const char *)bssid, 6));
  if (it == beaconSec.end()) return false;
  out = it->second;
  return true;
}
