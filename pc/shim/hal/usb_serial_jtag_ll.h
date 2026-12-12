#pragma once
// PC version: the board's USB serial registers. Only the frame counter is read
// (REG_READ(USB_SERIAL_JTAG_FRAM_NUM_REG), in Arduino.h): on a PC it always
// moves, as if a PC were on the USB lines (the companion's pipe stands in).
#include <Arduino.h>
