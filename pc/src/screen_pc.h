#pragma once
// PC version: the board's screen, buttons and USB serial, in a terminal.
#include <cstdint>
#include <string>

// ---- the LCD (called by the TFT_eSPI stand-in) ----
void screenPcBegin();
void screenPcSetRotation(uint8_t r);  // 1 = landscape, 3 = flipped (Settings > Screen flip)
void screenPcFill(uint16_t color);
// data is RGB565; swap = false means each pixel is stored byte-swapped (as TFT_eSprite keeps it).
void screenPcPushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *data, bool swap);
void screenPcBacklight(uint32_t duty);  // 0..255; 0 = screen off

// ---- the terminal ----
enum ScreenMode : uint8_t { MODE_AUTO, MODE_FULL, MODE_COMPACT };
bool screenPcStartTerminal(ScreenMode mode);  // false: no console (headless runs)
void screenPcStopTerminal();
void screenPcCycleMode();  // Tab: full <-> compact
void screenPcForceRedraw();  // the window changed size
void screenPcNotice(const std::string &text);  // a PC message on the status line (empty: clears it)
void screenPcClearNotice(const std::string &prefix);  // clears it only if it starts with prefix
void screenPcStatus(const std::string &text);  // a lasting label under the screen ("EXTERNAL DISPLAY"); empty: none
void screenPcSerialLine(const std::string &line);  // the board's last serial line, for the status line
bool screenPcSavePng(const std::string &path);
void pcGlcdText(uint16_t *buf, int bw, int bh, int x, int y, const char *s, uint16_t fg);  // tft_pc.cpp

// ---- the buttons ----
// Held right now (keyboard): read by digitalRead() for GPIO 0 and 14.
bool buttonPcUpperHeld();
bool buttonPcLowerHeld();
void buttonPcSet(bool upper, bool down);  // the keyboard thread and test scripts
void buttonPcLongPress(bool upper);       // Shift + arrow: hold that button for 1 s
bool screenPcFlipped();
