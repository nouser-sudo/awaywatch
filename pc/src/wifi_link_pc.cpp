// PC version of wifi_link.cpp. The board joins the network in
// awaywatch_config.h; the PC version never joins anything and never includes
// that file (so the WiFi password is not in the program): "your network" is the
// one the PC itself is on.
#include "wifi_link.h"
#include <WiFi.h>
#include <atomic>

namespace {
std::atomic<int> users{0};
}

bool wifiLinkConfigured() { return WiFi.status() == WL_CONNECTED; }
void wifiLinkAcquire() { users++; }
void wifiLinkRelease() {
  if (users > 0) users--;
}
bool wifiLinkUp() { return WiFi.status() == WL_CONNECTED; }
bool wifiLinkWanted() { return users > 0; }

const char *wifiLinkSsid() {
  static char buf[33];
  strlcpy(buf, WiFi.status() == WL_CONNECTED ? WiFi.SSID().c_str() : "", sizeof buf);
  return buf;
}

const char *wifiLinkStatusText() {
  static char buf[64];
  if (WiFi.status() != WL_CONNECTED) return "the PC isn't on WiFi";
  snprintf(buf, sizeof buf, "the PC is on \"%s\"", wifiLinkSsid());
  return buf;
}

void wifiLinkService(uint32_t) {}
