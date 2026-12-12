#pragma once
// PC version: the parts of the ESP32 BLE library the passive scanner
// (scan_ble.cpp) uses. Adverts come from Windows' Bluetooth through a small
// helper program (awaywatch-ble.exe, pc/src/ble_helper.cs) that listens
// passively and prints one line per advert (pc/src/ble_pc.cpp).
#include <Arduino.h>
#include <string>

typedef uint8_t esp_bd_addr_t[6];
typedef uint8_t esp_ble_addr_type_t;

class BLEAddress {
 public:
  BLEAddress() { memset(a_, 0, 6); }
  explicit BLEAddress(const uint8_t a[6]) { memcpy(a_, a, 6); }
  esp_bd_addr_t *getNative() { return &a_; }
  std::string toString() const {
    char s[18];
    snprintf(s, sizeof s, "%02x:%02x:%02x:%02x:%02x:%02x", a_[0], a_[1], a_[2], a_[3], a_[4], a_[5]);
    return s;
  }

 private:
  esp_bd_addr_t a_;
};

class BLEAdvertisedDevice {
 public:
  BLEAdvertisedDevice(const uint8_t addr[6], uint8_t type, int rssi, const uint8_t *payload, size_t len)
      : addr_(addr), type_(type), rssi_(rssi), len_(len > sizeof payload_ ? sizeof payload_ : len) {
    memcpy(payload_, payload, len_);
  }
  uint8_t *getPayload() { return payload_; }
  size_t getPayloadLength() { return len_; }
  BLEAddress getAddress() { return addr_; }
  int getRSSI() { return rssi_; }
  esp_ble_addr_type_t getAddressType() { return type_; }

 private:
  BLEAddress addr_;
  uint8_t type_;
  int rssi_;
  size_t len_;
  uint8_t payload_[255];
};

class BLEAdvertisedDeviceCallbacks {
 public:
  virtual ~BLEAdvertisedDeviceCallbacks() {}
  virtual void onResult(BLEAdvertisedDevice d) = 0;
};

class BLEScanResults {};

class BLEScan {
 public:
  void setAdvertisedDeviceCallbacks(BLEAdvertisedDeviceCallbacks *cb, bool wantDuplicates = false,
                                    bool shouldParse = true);
  void setActiveScan(bool active);  // the PC version only ever listens passively
  void setInterval(uint16_t) {}
  void setWindow(uint16_t) {}
  bool start(uint32_t duration, void (*done)(BLEScanResults), bool isContinue = false);
  void stop();
};

class BLEDevice {
 public:
  static void init(const std::string &name);
  static BLEScan *getScan();
  static bool getInitialized();
};
