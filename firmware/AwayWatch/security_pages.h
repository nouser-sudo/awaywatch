#pragma once
// Security tools.
//
// PASSIVE, like the scanners: the board only listens.
//   myNetPage     "My network"    your WiFi's security as broadcast, twins and lookalikes (page_mynet.cpp)
//   attackPage    "Attack watch"  floods of WiFi disconnect frames and Bluetooth pop-up spam (page_deauth.cpp, page_btspam.cpp)
//   probePage     "Leak watch"    what nearby devices give away: WiFi network names they call out for, Bluetooth names and fixed addresses (page_probes.cpp)
//
// ACTIVE (sends probe requests, after an on-screen confirm):
//   karmaPage     "Fake hotspots"  does a fake access point answer a made-up network name? (page_karma.cpp)

#include "pages.h"

extern const Page myNetPage, attackPage, probePage, karmaPage;
// "Security log": everything worth knowing later, kept in flash (page_seclog.cpp, seclog.h).
extern const Page secLogPage;
// "Hidden cameras": listen-only signs of WiFi cameras nearby (page_cameras.cpp).
extern const Page camerasPage;
// Finder hands the listener back (it acquires it for Hidden cameras first):
// the next enter goes straight to the pick list, with what was heard kept.
void camerasResume();
// Bluetooth spam: floods of fake pair-me pop-ups (page_btspam.cpp). btSpamService() watches in the background;
// Attack watch shows it (btSpamDrawSection: y to y + 54).
void btSpamService(uint32_t nowMs);
bool btSpamAttack();
void btSpamResetCounts();  // the "since the page opened" counts
void btSpamDrawSection(int y, uint32_t nowMs);
void btSpamLog();
// Show the log as "While you were away" (wakes the screen).
void secLogOpenAway();
// True once right after the "While you were away" view was closed (the home menu then
// starts at its top instead of on the Security log).
bool secLogLeftAway();

// Your network: the SSID from awaywatch_config.h (in the PC version, the
// network the PC is on). True if this access point broadcasts one of them and is one you trust
// (learned on the My network page). Used to mark "yours" on the other pages.
bool netsecIsMyAp(const uint8_t bssid[6]);
bool netsecIsMySsid(const char *ssid);
