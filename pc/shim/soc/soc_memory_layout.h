#pragma once
#include <Arduino.h>
inline bool esp_ptr_external_ram(const void *) { return true; }  // as on the board: the frame buffer is in PSRAM
