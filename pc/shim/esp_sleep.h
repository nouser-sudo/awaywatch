#pragma once
// PC version: "switching off" (the battery ran empty) quits the program.
#include <Arduino.h>
typedef int gpio_num_t;
esp_err_t esp_sleep_enable_ext0_wakeup(gpio_num_t pin, int level);
void esp_deep_sleep_start();
