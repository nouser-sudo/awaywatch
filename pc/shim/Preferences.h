#pragma once
// PC version: the ESP32 Preferences library (settings kept in the board's
// flash), stored in pc\data\nvs\<namespace>.bin (pc/src/prefs_pc.cpp).
#include <Arduino.h>

class Preferences {
 public:
  bool begin(const char *name, bool readOnly = false, const char *partition = nullptr);
  void end();
  bool clear();
  bool remove(const char *key);
  bool isKey(const char *key);
  size_t freeEntries() { return 400; }

  size_t putUChar(const char *k, uint8_t v) { return putRaw(k, 'B', &v, 1); }
  size_t putUShort(const char *k, uint16_t v) { return putRaw(k, 'S', &v, 2); }
  size_t putInt(const char *k, int32_t v) { return putRaw(k, 'i', &v, 4); }
  size_t putUInt(const char *k, uint32_t v) { return putRaw(k, 'I', &v, 4); }
  size_t putLong(const char *k, int32_t v) { return putRaw(k, 'i', &v, 4); }
  size_t putULong(const char *k, uint32_t v) { return putRaw(k, 'I', &v, 4); }
  size_t putFloat(const char *k, float v) { return putRaw(k, 'b', &v, 4); }
  size_t putBool(const char *k, bool v) { uint8_t b = v; return putRaw(k, 'B', &b, 1); }
  size_t putString(const char *k, const char *v) { return putRaw(k, 's', v, strlen(v)); }
  size_t putString(const char *k, const String &v) { return putString(k, v.c_str()); }
  size_t putBytes(const char *k, const void *v, size_t n) { return putRaw(k, 'b', v, n); }

  uint8_t getUChar(const char *k, uint8_t d = 0) { getRaw(k, 'B', &d, 1); return d; }
  uint16_t getUShort(const char *k, uint16_t d = 0) { getRaw(k, 'S', &d, 2); return d; }
  int32_t getInt(const char *k, int32_t d = 0) { getRaw(k, 'i', &d, 4); return d; }
  uint32_t getUInt(const char *k, uint32_t d = 0) { getRaw(k, 'I', &d, 4); return d; }
  int32_t getLong(const char *k, int32_t d = 0) { getRaw(k, 'i', &d, 4); return d; }
  uint32_t getULong(const char *k, uint32_t d = 0) { getRaw(k, 'I', &d, 4); return d; }
  float getFloat(const char *k, float d = 0) { getRaw(k, 'b', &d, 4); return d; }
  bool getBool(const char *k, bool d = false) {
    uint8_t b = d;
    getRaw(k, 'B', &b, 1);
    return b;
  }
  String getString(const char *k, const String &d = String());
  size_t getBytesLength(const char *k);
  size_t getBytes(const char *k, void *buf, size_t maxLen);

 private:
  size_t putRaw(const char *k, char type, const void *v, size_t n);
  bool getRaw(const char *k, char type, void *out, size_t n);
  char ns_[16] = "";
  bool open_ = false, readOnly_ = false;
};
