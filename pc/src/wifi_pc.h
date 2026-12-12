#pragma once
// PC version: extras of the WiFi stand-in (pc/src/wifi_pc.cpp).
#include <cstdint>
void wifiPcSetFake(const char *file);  // --fake-wifi: read access points from a file instead of Windows
void wifiPcFastScans(bool on);         // scan every 4 s (a page focuses one network), else every 12 s
uint32_t wifiPcWindowsScans();         // scans Windows has finished (its own or asked for)
uint32_t wifiPcAgeMs(uint8_t i);       // how long ago Windows heard scan result i
// What scan result i really covers, from its beacon's HT/VHT/HE operation
// elements: a width of 20, 40, 80 or 160 MHz centred on that channel number.
uint8_t wifiPcCenterChannel(uint8_t i);
uint8_t wifiPcWidthMhz(uint8_t i);
// The RSN details (key management, frame protection) of an access point's last
// beacon, from Windows' scan results: what the board listens to beacons for.
struct BeaconSecurity;
bool wifiPcBeaconSecurity(const uint8_t bssid[6], BeaconSecurity &out);
