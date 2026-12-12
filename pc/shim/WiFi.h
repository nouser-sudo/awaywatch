#pragma once
// PC version: the Arduino WiFi calls the firmware uses, answered by Windows'
// WiFi (pc/src/wifi_pc.cpp). Scans see 2.4, 5 and 6 GHz. "Joined" means the
// PC's own WiFi connection: the PC version never joins a network itself, and
// never reads the WiFi password in awaywatch_config.h.
#include <Arduino.h>
#include "esp_wifi.h"

typedef enum { WIFI_OFF = 0, WIFI_STA = 1, WIFI_AP = 2, WIFI_AP_STA = 3 } wifi_mode_t;
typedef enum {
  WL_IDLE_STATUS = 0,
  WL_NO_SSID_AVAIL = 1,
  WL_SCAN_COMPLETED = 2,
  WL_CONNECTED = 3,
  WL_CONNECT_FAILED = 4,
  WL_CONNECTION_LOST = 5,
  WL_DISCONNECTED = 6,
  WL_NO_SHIELD = 255,
} wl_status_t;
#define WIFI_SCAN_RUNNING (-1)
#define WIFI_SCAN_FAILED (-2)

class WiFiClass {
 public:
  bool mode(wifi_mode_t m);
  wifi_mode_t getMode();
  void persistent(bool) {}
  bool setAutoReconnect(bool) { return true; }
  wl_status_t begin(const char *ssid, const char *pass);  // never joins (see above)
  bool disconnect(bool wifioff = false, bool eraseap = false);
  wl_status_t status();

  // passive: Windows decides how it scans; with ssid set it asks for that one
  // name (the fake-hotspot test, an active scan).
  int16_t scanNetworks(bool async = false, bool show_hidden = false, bool passive = false,
                       uint32_t max_ms_per_chan = 300, uint8_t channel = 0, const char *ssid = nullptr,
                       const uint8_t *bssid = nullptr);
  int16_t scanComplete();
  void scanDelete();
  String SSID(uint8_t i);
  uint8_t *BSSID(uint8_t i);
  int32_t RSSI(uint8_t i);
  int32_t channel(uint8_t i);
  uint8_t band(uint8_t i);  // PC only: 2, 5 or 6 (GHz)
  void *getScanInfoByIndex(int i);

  // The PC's current WiFi connection.
  String SSID();
  int8_t RSSI();
  int32_t channel();
  uint8_t band();  // PC only
  IPAddress localIP();
  IPAddress gatewayIP();
  IPAddress subnetMask();
  IPAddress dnsIP(uint8_t n = 0);
  String macAddress();
  int hostByName(const char *host, IPAddress &out);
};
extern WiFiClass WiFi;

class WiFiClient {
 public:
  int available() { return 0; }
  int read() { return -1; }
  int read(uint8_t *, size_t) { return -1; }
  bool connected() { return false; }
  void stop() {}
  void setTimeout(uint32_t) {}
};
