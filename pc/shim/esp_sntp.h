#pragma once
// PC version: internet time. Windows keeps the PC's clock right, so
// configTime() reports a sync at once (arduino_pc.cpp).
#include <Arduino.h>
struct timeval;
typedef void (*sntp_sync_time_cb_t)(struct timeval *tv);
void sntp_set_time_sync_notification_cb(sntp_sync_time_cb_t callback);
