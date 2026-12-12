#pragma once
// Template for awaywatch_config.h. The firmware uses awaywatch_config.h when it
// exists, and this file otherwise. Both are optional: AwayWatch works without
// joining any WiFi. A network here is only used to set the clock from the
// internet and to know which network "My network" should check.
// awaywatch_config.h is listed in .gitignore: don't commit it or paste it anywhere.

#define WIFI_SSID      ""   // a network you trust (it must offer 2.4 GHz), or "" for none
#define WIFI_PASSWORD  ""
#define AWAYWATCH_CONFIG_IS_EXAMPLE 1
