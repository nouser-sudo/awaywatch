#pragma once
// PC version: things the PC parts share (not used by the firmware itself).
#include <cstddef>
#include <string>

// Where the PC version keeps the board's flash: settings (nvs\), files (ffat\)
// and serial.log. %USERPROFILE%\.awaywatch\pc unless --data says otherwise.
const std::string &pcDataDir();
std::string pcDataPath(const std::string &rel);
void pcSetDataDir(const std::string &dir);

// The board's USB serial port: bytes in (as if the PC sent them) and a tap on
// everything it prints (the companion link gets both).
void serialPcInject(const char *s, size_t n);
typedef void (*SerialTap)(const char *s, size_t n);
void serialPcSetTap(SerialTap tap);
void serialPcEcho(bool on);  // also print the serial output on stdout (headless runs)
void serialPcOpenLog();

void pcRequestQuit(int code);  // ends the main loop
bool pcQuitRequested();
int pcQuitCode();
bool pcRestartRequested();     // ESP.restart(): pc_main starts a fresh copy of itself
bool pcHeadless();             // a test run without the terminal view: night mode by the clock stays off


// Time (arduino_pc.cpp). --virtual-clock: time moves only with the firmware's
// own waits, for repeatable scripted runs. pcVirtualLoopDone() after each loop().
void pcSetVirtualClock(bool on);
void pcVirtualLoopDone();
bool pcVirtualClock();
void pcVirtualHold(uint32_t ms);  // virtual clock: stop the main thread's time at ms (UINT32_MAX: no stop)
