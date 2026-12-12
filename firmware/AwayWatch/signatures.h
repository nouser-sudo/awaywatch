// The detector's signatures (included inside detect.cpp's SIGS[] table).
// {kind, number, text, type, confidence, what it is}
// Sources and false-positive notes for every line: docs/SIGNATURES.md.
// HIGH = an official registry / spec number only that kind of device uses;
// MEDIUM = consistent public research, or a registry number shared with
// sibling products; LOW = a hint that ordinary gadgets share too.

// ---- licence-plate cameras (Flock Safety) ----
{SIG_BLE_NAME, 0, "FS Ext Battery", DT_ALPR, CONF_MED, "Flock camera battery"},
{SIG_WIFI_SSID, 0, "Flock", DT_ALPR, CONF_MED, "Flock ALPR camera"},
{SIG_BLE_NAME, 0, "Pigvision", DT_ALPR, CONF_LOW, "Possible ALPR camera"},
{SIG_BLE_NAME, 0, "Penguin", DT_ALPR, CONF_LOW, "Possible ALPR camera"},
{SIG_WIFI_SSID, 0, "Pigvision", DT_ALPR, CONF_LOW, "Possible ALPR camera"},

// ---- body cameras, tasers (Axon, formerly TASER International) ----
{SIG_BLE_OUI, 0x0025DF, nullptr, DT_BODYCAM, CONF_HIGH, "Axon body cam / Taser"},
{SIG_WIFI_OUI, 0x0025DF, nullptr, DT_BODYCAM, CONF_HIGH, "Axon device"},
{SIG_BLE_COMPANY, 0x034D, nullptr, DT_BODYCAM, CONF_HIGH, "Axon body cam / Taser"},
{SIG_BLE_SVC, 0xFC81, nullptr, DT_BODYCAM, CONF_MED, "Axon device"},

// ---- camera glasses (Meta, Ray-Ban Meta); Quest headsets share these ----
{SIG_BLE_SVC, 0xFD5F, nullptr, DT_GLASSES, CONF_MED, "Meta glasses / headset"},
{SIG_BLE_COMPANY, 0x0D53, nullptr, DT_GLASSES, CONF_MED, "Ray-Ban (Luxottica)"},
{SIG_BLE_COMPANY, 0x058E, nullptr, DT_GLASSES, CONF_MED, "Meta glasses / headset"},
{SIG_BLE_COMPANY, 0x01AB, nullptr, DT_GLASSES, CONF_LOW, "Meta device"},

// ---- drones (ASTM F3411 Remote ID over Bluetooth) ----
{SIG_BLE_SVC, 0xFFFA, nullptr, DT_DRONE, CONF_HIGH, "Drone (Remote ID)"},

// ---- serial Bluetooth LE modules, as used in some card skimmers ----
// (Most skimmers use HC-05/06, Bluetooth Classic, which this scan can't hear.)
{SIG_BLE_NAME, 0, "HC-08", DT_SKIMMER, CONF_LOW, "Serial BT module HC-08"},
{SIG_BLE_NAME, 0, "HMSoft", DT_SKIMMER, CONF_LOW, "Serial BT module HM-10"},
{SIG_BLE_NAME, 0, "JDY-08", DT_SKIMMER, CONF_LOW, "Serial BT module JDY-08"},
{SIG_BLE_NAME, 0, "BT05", DT_SKIMMER, CONF_LOW, "Serial BT module BT05"},
{SIG_BLE_NAME, 0, "HC-05", DT_SKIMMER, CONF_LOW, "Serial BT module HC-05"},
{SIG_BLE_NAME, 0, "HC-06", DT_SKIMMER, CONF_LOW, "Serial BT module HC-06"},

// ---- hacking gadgets ----
{SIG_BLE_SVC, 0x3081, nullptr, DT_HACKTOOL, CONF_HIGH, "Flipper Zero"},
{SIG_BLE_SVC, 0x3082, nullptr, DT_HACKTOOL, CONF_HIGH, "Flipper Zero"},
{SIG_BLE_SVC, 0x3083, nullptr, DT_HACKTOOL, CONF_HIGH, "Flipper Zero"},
{SIG_BLE_SVC, 0x3080, nullptr, DT_HACKTOOL, CONF_MED, "Flipper Zero"},
{SIG_BLE_COMPANY, 0x0E29, nullptr, DT_HACKTOOL, CONF_HIGH, "Flipper Zero"},
{SIG_BLE_NAME, 0, "Flipper", DT_HACKTOOL, CONF_MED, "Flipper Zero"},
{SIG_WIFI_BSSID, 0, "de:ad:be:ef:de:ad", DT_HACKTOOL, CONF_HIGH, "Pwnagotchi"},
{SIG_WIFI_OUI, 0x001337, nullptr, DT_HACKTOOL, CONF_LOW, "Possible WiFi Pineapple"},
