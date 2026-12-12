#pragma once
// PC version: the parts of the Arduino core (ESP32 core 2.0.14) and ESP-IDF
// that the firmware uses, rebuilt on Windows. See pc/README.md.
#include <cstdint>
#include <cstddef>
#include <cstring>
#include <cstdio>
#include <cstdlib>
#include <cstdarg>
#include <cmath>
#include <math.h>
#include <ctime>
#include <cctype>
#include <climits>
#include <algorithm>
#include <string>
#include <strings.h>

typedef uint8_t byte;
#ifndef __RPCNDR_H__  // Windows' RPC headers (wlanapi.h) have their own
typedef bool boolean;
#endif
#ifdef _WIN32
typedef long suseconds_t;  // struct timeval's tv_usec
#endif
using std::max;
using std::isnan;  // the board's math.h has them as macros
using std::isinf;
using std::min;

#define PROGMEM
#define PSTR(s) (s)
#define F(s) (s)
#define IRAM_ATTR
#define DRAM_ATTR
#define RTC_DATA_ATTR
#define pgm_read_byte(a) (*(const uint8_t *)(a))
#define pgm_read_word(a) (*(const uint16_t *)(a))
#define pgm_read_dword(a) (*(const uint32_t *)(a))
#define pgm_read_ptr(a) (*(const void *const *)(a))

#define HIGH 1
#define LOW 0
#define INPUT 0x01
#define OUTPUT 0x03
#define INPUT_PULLUP 0x05
#define INPUT_PULLDOWN 0x09

#ifndef PI
#define PI 3.1415926535897932384626433832795
#endif
#define HALF_PI 1.5707963267948966192313216916398
#define TWO_PI 6.283185307179586476925286766559
#define DEG_TO_RAD 0.017453292519943295769236907684886
#define RAD_TO_DEG 57.295779513082320876798154814105
#define constrain(amt, low, high) ((amt) < (low) ? (low) : ((amt) > (high) ? (high) : (amt)))
#define radians(deg) ((deg) * DEG_TO_RAD)
#define degrees(rad) ((rad) * RAD_TO_DEG)
#define sq(x) ((x) * (x))
#define bitRead(value, bit) (((value) >> (bit)) & 0x01)
#define bitSet(value, bit) ((value) |= (1UL << (bit)))
#define bitClear(value, bit) ((value) &= ~(1UL << (bit)))
#define lowByte(w) ((uint8_t)((w) & 0xff))
#define highByte(w) ((uint8_t)((w) >> 8))
inline long map(long x, long in_min, long in_max, long out_min, long out_max) {
  return (x - in_min) * (out_max - out_min) / (in_max - in_min) + out_min;
}

// ---- time, pins, randomness (pc/src/arduino_pc.cpp) ----
uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
void delayMicroseconds(uint32_t us);
void yield();
void pinMode(uint8_t pin, uint8_t mode);
void digitalWrite(uint8_t pin, uint8_t val);
int digitalRead(uint8_t pin);
int analogRead(uint8_t pin);
uint32_t analogReadMilliVolts(uint8_t pin);
long random(long howbig);
long random(long howsmall, long howbig);
void randomSeed(unsigned long seed);
uint32_t esp_random();
float temperatureRead();
bool psramFound();
// Backlight PWM: the PC screen dims with it.
void ledcSetup(uint8_t ch, double freq, uint8_t bits);
void ledcAttachPin(uint8_t pin, uint8_t ch);
void ledcWrite(uint8_t ch, uint32_t duty);
// settimeofday: the PC's clock is always set, so this only notes the difference.
struct timeval;
struct timezone;
int settimeofday(const struct timeval *tv, const struct timezone *tz);
void configTime(long gmtOffset_sec, int daylightOffset_sec, const char *server1, const char *server2 = nullptr,
                const char *server3 = nullptr);

size_t strlcpy(char *dst, const char *src, size_t size);
size_t strlcat(char *dst, const char *src, size_t size);

// ---- String (only what the firmware uses) ----
class String {
 public:
  String() {}
  String(const char *s) : s_(s ? s : "") {}
  String(const std::string &s) : s_(s) {}
  String(char c) : s_(1, c) {}
  explicit String(int v) : s_(std::to_string(v)) {}
  explicit String(unsigned v) : s_(std::to_string(v)) {}
  explicit String(long v) : s_(std::to_string(v)) {}
  explicit String(unsigned long v) : s_(std::to_string(v)) {}
  const char *c_str() const { return s_.c_str(); }
  unsigned length() const { return (unsigned)s_.size(); }
  bool isEmpty() const { return s_.empty(); }
  bool operator==(const String &o) const { return s_ == o.s_; }
  bool operator==(const char *o) const { return s_ == (o ? o : ""); }
  bool operator!=(const String &o) const { return s_ != o.s_; }
  bool operator!=(const char *o) const { return !(*this == o); }
  String &operator+=(const String &o) { s_ += o.s_; return *this; }
  String &operator+=(const char *o) { s_ += o ? o : ""; return *this; }
  String &operator+=(char c) { s_ += c; return *this; }
  friend String operator+(const String &a, const String &b) { return String(a.s_ + b.s_); }
  friend String operator+(const String &a, const char *b) { return String(a.s_ + (b ? b : "")); }
  friend String operator+(const char *a, const String &b) { return String((a ? a : "") + b.s_); }
  char operator[](unsigned i) const { return i < s_.size() ? s_[i] : 0; }
  int indexOf(char c, unsigned from = 0) const { auto p = s_.find(c, from); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const char *t, unsigned from = 0) const { auto p = s_.find(t, from); return p == std::string::npos ? -1 : (int)p; }
  String substring(unsigned from) const { return from < s_.size() ? String(s_.substr(from)) : String(); }
  String substring(unsigned from, unsigned to) const {
    if (from >= s_.size() || to <= from) return String();
    return String(s_.substr(from, to - from));
  }
  long toInt() const { return atol(s_.c_str()); }
  float toFloat() const { return (float)atof(s_.c_str()); }
  void trim() {
    size_t a = s_.find_first_not_of(" \t\r\n"), b = s_.find_last_not_of(" \t\r\n");
    s_ = a == std::string::npos ? "" : s_.substr(a, b - a + 1);
  }
  bool startsWith(const char *p) const { return s_.rfind(p, 0) == 0; }
  bool endsWith(const char *p) const {
    size_t n = strlen(p);
    return s_.size() >= n && s_.compare(s_.size() - n, n, p) == 0;
  }
  void toCharArray(char *buf, unsigned n) const { strlcpy(buf, s_.c_str(), n); }
  const std::string &std() const { return s_; }

 private:
  std::string s_;
};

// ---- Print / Serial ----
class Print {
 public:
  virtual ~Print() {}
  virtual size_t write(uint8_t c) = 0;
  virtual size_t write(const uint8_t *buf, size_t n) {
    size_t k = 0;
    while (n--) k += write(*buf++);
    return k;
  }
  size_t write(const char *s) { return s ? write((const uint8_t *)s, strlen(s)) : 0; }
  size_t write(const char *s, size_t n) { return write((const uint8_t *)s, n); }
  size_t printf(const char *fmt, ...) __attribute__((format(printf, 2, 3)));
  size_t print(const char *s) { return write(s); }
  size_t print(const String &s) { return write(s.c_str()); }
  size_t print(char c) { return write((uint8_t)c); }
  size_t print(int v) { return printf("%d", v); }
  size_t print(unsigned v) { return printf("%u", v); }
  size_t print(long v) { return printf("%ld", v); }
  size_t print(unsigned long v) { return printf("%lu", v); }
  size_t print(double v, int digits = 2) { return printf("%.*f", digits, v); }
  size_t println() { return write("\r\n"); }
  template <typename T>
  size_t println(T v) { size_t n = print(v); return n + println(); }
  size_t println(double v, int digits) { size_t n = print(v, digits); return n + println(); }
};

// The board's USB serial port. On the PC its output goes to the log
// (pc\data\serial.log, and the status line), and its input comes from the
// command line in the window (":"), test scripts and the companion link.
class HWCDC : public Print {
 public:
  void begin(unsigned long baud = 115200) { (void)baud; }
  void end() {}
  void setTxBufferSize(size_t) {}
  void setRxBufferSize(size_t) {}
  void setTxTimeoutMs(uint32_t) {}
  void setDebugOutput(bool) {}
  int available();
  int read();
  int peek();
  int availableForWrite() { return 4096; }
  void flush() {}
  operator bool() const { return true; }
  size_t write(uint8_t c) override;
  size_t write(const uint8_t *buf, size_t n) override;
  using Print::write;
};
extern HWCDC Serial;

class IPAddress {
 public:
  IPAddress() {}
  IPAddress(uint8_t a, uint8_t b, uint8_t c, uint8_t d) : b_{a, b, c, d} {}
  IPAddress(uint32_t v) { memcpy(b_, &v, 4); }  // network order, as lwIP keeps it
  operator uint32_t() const { uint32_t v; memcpy(&v, b_, 4); return v; }
  uint8_t operator[](int i) const { return b_[i & 3]; }
  uint8_t &operator[](int i) { return b_[i & 3]; }
  bool operator==(const IPAddress &o) const { return !memcmp(b_, o.b_, 4); }
  bool operator!=(const IPAddress &o) const { return !(*this == o); }
  String toString() const {
    char s[16];
    snprintf(s, sizeof s, "%u.%u.%u.%u", b_[0], b_[1], b_[2], b_[3]);
    return String(s);
  }
  bool fromString(const char *s) {
    unsigned a, b, c, d;
    if (sscanf(s, "%u.%u.%u.%u", &a, &b, &c, &d) != 4 || a > 255 || b > 255 || c > 255 || d > 255) return false;
    b_[0] = a; b_[1] = b; b_[2] = c; b_[3] = d;
    return true;
  }

 private:
  uint8_t b_[4] = {0, 0, 0, 0};
};

class EspClass {
 public:
  void restart();
  const char *getChipModel() { return "PC version"; }
  uint8_t getChipRevision() { return 0; }
  uint32_t getCpuFreqMHz() { return 0; }
  uint32_t getFlashChipSize() { return 0; }
  uint32_t getFreeHeap() { return 256 * 1024; }
  uint32_t getHeapSize() { return 320 * 1024; }
  uint32_t getMinFreeHeap() { return 200 * 1024; }
  uint32_t getMaxAllocHeap() { return 128 * 1024; }
  uint32_t getPsramSize() { return 8u << 20; }
  uint32_t getFreePsram() { return 6u << 20; }
};
extern EspClass ESP;

// ---- ESP-IDF basics ----
typedef int esp_err_t;
#define ESP_OK 0
#define ESP_FAIL -1
#define ESP_ERR_NO_MEM 0x101
#define ESP_ERR_INVALID_ARG 0x102
#define ESP_ERR_INVALID_STATE 0x103
#define ESP_ERR_NOT_FOUND 0x105
typedef enum {
  ESP_RST_UNKNOWN,
  ESP_RST_POWERON,
  ESP_RST_EXT,
  ESP_RST_SW,
  ESP_RST_PANIC,
  ESP_RST_INT_WDT,
  ESP_RST_TASK_WDT,
  ESP_RST_WDT,
  ESP_RST_DEEPSLEEP,
  ESP_RST_BROWNOUT,
  ESP_RST_SDIO,
} esp_reset_reason_t;
esp_reset_reason_t esp_reset_reason();
typedef enum { ESP_MAC_WIFI_STA, ESP_MAC_WIFI_SOFTAP, ESP_MAC_BT, ESP_MAC_ETH } esp_mac_type_t;
esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type);

#define MALLOC_CAP_EXEC (1 << 0)
#define MALLOC_CAP_32BIT (1 << 1)
#define MALLOC_CAP_8BIT (1 << 2)
#define MALLOC_CAP_DMA (1 << 3)
#define MALLOC_CAP_SPIRAM (1 << 10)
#define MALLOC_CAP_INTERNAL (1 << 11)
#define MALLOC_CAP_DEFAULT (1 << 12)
void *heap_caps_malloc(size_t size, uint32_t caps);
void *heap_caps_calloc(size_t n, size_t size, uint32_t caps);
void *heap_caps_realloc(void *p, size_t size, uint32_t caps);
void heap_caps_free(void *p);
// Sizes as unsigned: size_t is 32-bit on the board, and the firmware prints them with %u.
unsigned heap_caps_get_free_size(uint32_t caps);
unsigned heap_caps_get_total_size(uint32_t caps);
unsigned heap_caps_get_minimum_free_size(uint32_t caps);
unsigned heap_caps_get_largest_free_block(uint32_t caps);

// The board's USB serial frame counter (page_tools.cpp watches it to tell a
// PC on the USB lines from a charger): on the PC it always moves.
uint32_t pcUsbFrameCounter();
#define REG_READ(r) pcUsbFrameCounter()
#define USB_SERIAL_JTAG_FRAM_NUM_REG 0
#define USB_SERIAL_JTAG_SOF_FRAME_INDEX 0x7FF

#include "freertos/FreeRTOS.h"
