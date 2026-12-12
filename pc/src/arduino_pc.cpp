// PC version: the Arduino core and ESP-IDF calls the firmware uses
// (pc/shim/Arduino.h, freertos/FreeRTOS.h), on Windows.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <bcrypt.h>
#include <timeapi.h>  // timeBeginPeriod
#include <Arduino.h>
#include <esp_sleep.h>
#include <atomic>
#include <condition_variable>
#include <deque>
#include <mutex>
#include <memory>
#include <thread>
#include <sys/stat.h>
#include <direct.h>
#include "pc.h"
#include "screen_pc.h"
#include <esp_sntp.h>
#include <sys/time.h>

// ---------------- time ----------------

namespace {
LARGE_INTEGER qpcFreq, qpcStart;
struct TimeInit {
  TimeInit() {
    QueryPerformanceFrequency(&qpcFreq);
    QueryPerformanceCounter(&qpcStart);
    timeBeginPeriod(1);  // Sleep(1) sleeps about 1 ms, like the board's delay(1)
  }
} timeInit;
uint64_t ticksUs() {
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  return (uint64_t)((now.QuadPart - qpcStart.QuadPart) * 1000000.0 / qpcFreq.QuadPart);
}
// --virtual-clock: time moves only when the firmware's main thread waits
// (delay) or finishes a loop (pcVirtualLoopDone), so a scripted run gives the
// same result however busy the PC is. Other threads' delays wait for it.
std::atomic<bool> vclock{false};
std::atomic<uint64_t> vnowUs{0};
const DWORD mainThread = GetCurrentThreadId();  // static initialisers run on the main thread
uint64_t nowUs() { return vclock ? vnowUs.load() : ticksUs(); }
// A task started under the virtual clock: set once it first waits or ends.
thread_local std::atomic<bool> *taskSettled = nullptr;
// A test script's next step: the main thread's clock stops there until the
// script has done the step, so every step lands at the same moment each run.
std::atomic<uint64_t> holdUs{UINT64_MAX};
void vwait(uint64_t us) {
  if (GetCurrentThreadId() == mainThread) {
    uint64_t target = vnowUs + us;
    while (target > holdUs && !pcQuitRequested()) {
      if (vnowUs < holdUs) vnowUs = holdUs.load();
      Sleep(1);
    }
    vnowUs = target;
    Sleep(0);
    return;
  }
  if (taskSettled) {
    *taskSettled = true;
    taskSettled = nullptr;
  }
  uint64_t until = vnowUs + us;
  while (vnowUs < until && !pcQuitRequested()) Sleep(1);
}
}  // namespace

void pcSetVirtualClock(bool on) { vclock = on; }
bool pcVirtualClock() { return vclock; }
void pcVirtualHold(uint32_t ms) { holdUs = ms == UINT32_MAX ? UINT64_MAX : (uint64_t)ms * 1000; }
void pcVirtualLoopDone() {
  if (vclock) vwait(1000);  // each pass of loop() counts as 1 ms
  else Sleep(1);            // the board's loop has a core to itself; a laptop's shouldn't spin
}

uint32_t millis() { return (uint32_t)(nowUs() / 1000); }
uint32_t micros() { return (uint32_t)nowUs(); }
void delay(uint32_t ms) {
  if (vclock) vwait((uint64_t)ms * 1000);
  else Sleep(ms);
}
void delayMicroseconds(uint32_t us) {
  if (vclock) {
    vwait(us);
    return;
  }
  uint64_t end = ticksUs() + us;
  while (ticksUs() < end) {
  }
}
void yield() { Sleep(0); }

// ---------------- pins ----------------
// The buttons: GPIO 0 ("BOOT") and GPIO 14 ("KEY"), pressed = LOW. With USB-C
// on the right GPIO 14 is the upper button; flipped, GPIO 0 is (input.cpp).

void pinMode(uint8_t, uint8_t) {}
void digitalWrite(uint8_t, uint8_t) {}
int digitalRead(uint8_t pin) {
  bool flipped = screenPcFlipped();
  bool upperPin = flipped ? pin == 0 : pin == 14;
  bool lowerPin = flipped ? pin == 14 : pin == 0;
  if (upperPin) return buttonPcUpperHeld() ? LOW : HIGH;
  if (lowerPin) return buttonPcLowerHeld() ? LOW : HIGH;
  return HIGH;
}
// The battery divider (GPIO 4): reads as USB power, 5.1 V, until the serial
// command "battmv N" pretends a battery at N millivolts (0: back to USB power).
static std::atomic<int> fakeBatteryMv{0};
void pcSetBatteryMv(int mv) { fakeBatteryMv = mv; }
int analogRead(uint8_t) { return 3000; }
uint32_t analogReadMilliVolts(uint8_t) { return fakeBatteryMv ? fakeBatteryMv / 2 : 2550; }
float temperatureRead() { return 40.0f; }
bool psramFound() { return true; }

void ledcSetup(uint8_t, double, uint8_t) {}
void ledcAttachPin(uint8_t, uint8_t) {}
void ledcWrite(uint8_t, uint32_t duty) { screenPcBacklight(duty); }

uint32_t pcUsbFrameCounter() {  // "on the USB lines", unless battmv pretends a battery
  static std::atomic<uint32_t> n{0};
  if (fakeBatteryMv) return n;
  return ++n & 0x7FF;
}

// ---------------- randomness ----------------
// random() uses the hardware generator until randomSeed() is called, then
// newlib's rand(), exactly as the ESP32 core does: seeded levels (Bricks)
// come out the same as on the board.
namespace {
bool useHw = true;
uint64_t newlibNext = 1;
int newlibRand() {
  newlibNext = newlibNext * 6364136223846793005ULL + 1;
  return (int)((newlibNext >> 32) & 0x7FFFFFFF);
}
}  // namespace

uint32_t esp_random() {
  uint32_t v = 0;
  BCryptGenRandom(nullptr, (PUCHAR)&v, sizeof v, BCRYPT_USE_SYSTEM_PREFERRED_RNG);
  return v;
}
void randomSeed(unsigned long seed) {
  if (seed) {
    newlibNext = seed;
    useHw = false;
  }
}
long random(long howbig) {
  if (howbig == 0) return 0;
  if (howbig < 0) return random(0, -howbig);
  uint32_t v = useHw ? esp_random() : (uint32_t)newlibRand();
  return (long)(v % (uint32_t)howbig);
}
long random(long howsmall, long howbig) {
  if (howsmall >= howbig) return howsmall;
  return random(howbig - howsmall) + howsmall;
}

// ---------------- strings ----------------

size_t strlcpy(char *dst, const char *src, size_t size) {
  size_t n = strlen(src);
  if (size) {
    size_t k = n < size - 1 ? n : size - 1;
    memcpy(dst, src, k);
    dst[k] = 0;
  }
  return n;
}
size_t strlcat(char *dst, const char *src, size_t size) {
  size_t d = strnlen(dst, size);
  if (d == size) return size + strlen(src);
  return d + strlcpy(dst + d, src, size - d);
}

size_t Print::printf(const char *fmt, ...) {
  char small[256];
  va_list ap;
  va_start(ap, fmt);
  int n = vsnprintf(small, sizeof small, fmt, ap);
  va_end(ap);
  if (n < 0) return 0;
  if ((size_t)n < sizeof small) return write((const uint8_t *)small, n);
  std::string big((size_t)n + 1, '\0');
  va_start(ap, fmt);
  vsnprintf(&big[0], big.size(), fmt, ap);
  va_end(ap);
  return write((const uint8_t *)big.data(), n);
}

// ---------------- the data folder ----------------

namespace {
std::string dataDir;
void makeDirs(const std::string &path) {
  std::string cur;
  for (size_t i = 0; i < path.size(); i++) {
    cur += path[i];
    if ((path[i] == '\\' || path[i] == '/') && cur.size() > 3) _mkdir(cur.c_str());
  }
  _mkdir(path.c_str());
}
}  // namespace

void pcSetDataDir(const std::string &dir) {
  dataDir = dir;
  makeDirs(dataDir);
}
const std::string &pcDataDir() {
  if (dataDir.empty()) {
    const char *home = getenv("USERPROFILE");  // beside the companion's own folder
    pcSetDataDir(std::string(home ? home : ".") + "\\.awaywatch\\pc");
  }
  return dataDir;
}
std::string pcDataPath(const std::string &rel) {
  std::string p = pcDataDir() + "\\" + rel;
  std::string dir = p.substr(0, p.find_last_of("\\/"));
  makeDirs(dir);
  return p;
}

// ---------------- the USB serial port ----------------

HWCDC Serial;

namespace {
std::mutex serialMtx;
std::deque<char> serialIn;
std::string lineBuf;
FILE *serialLog = nullptr;
SerialTap tap = nullptr;
bool echo = false;
}  // namespace

void serialPcOpenLog() {
  std::lock_guard<std::mutex> l(serialMtx);
  if (serialLog) return;
  std::string path = pcDataPath("serial.log"), prev = pcDataPath("serial-previous.log");
  DeleteFileA(prev.c_str());
  MoveFileA(path.c_str(), prev.c_str());
  serialLog = fopen(path.c_str(), "wb");
}

void serialPcInject(const char *s, size_t n) {
  std::lock_guard<std::mutex> l(serialMtx);
  serialIn.insert(serialIn.end(), s, s + n);
}
void serialPcSetTap(SerialTap t) { tap = t; }
void serialPcEcho(bool on) { echo = on; }

int HWCDC::available() {
  std::lock_guard<std::mutex> l(serialMtx);
  return (int)serialIn.size();
}
int HWCDC::read() {
  std::lock_guard<std::mutex> l(serialMtx);
  if (serialIn.empty()) return -1;
  int c = (unsigned char)serialIn.front();
  serialIn.pop_front();
  return c;
}
int HWCDC::peek() {
  std::lock_guard<std::mutex> l(serialMtx);
  return serialIn.empty() ? -1 : (unsigned char)serialIn.front();
}
size_t HWCDC::write(uint8_t c) { return write(&c, 1); }
size_t HWCDC::write(const uint8_t *buf, size_t n) {
  std::string done;
  {
    std::lock_guard<std::mutex> l(serialMtx);
    if (serialLog) {  // each line stamped with millis() (the virtual clock's, in a --virtual-clock run)
      static bool lineStart = true;
      for (size_t i = 0; i < n; i++) {
        if (lineStart) fprintf(serialLog, "%10lu ", (unsigned long)millis());
        fputc(buf[i], serialLog);
        lineStart = buf[i] == '\n';
      }
      fflush(serialLog);
    }
    if (echo) fwrite(buf, 1, n, stdout);
    for (size_t i = 0; i < n; i++) {
      char c = (char)buf[i];
      if (c == '\n') {
        if (!lineBuf.empty() && lineBuf[0] != '@') done = lineBuf;  // "@" lines are for the companion
        lineBuf.clear();
      } else if (c != '\r' && lineBuf.size() < 400) {
        lineBuf += c;
      }
    }
  }
  if (tap) tap((const char *)buf, n);
  if (!done.empty()) screenPcSerialLine(done);
  return n;
}

// ---------------- the chip ----------------

EspClass ESP;
namespace {
std::atomic<bool> quitFlag{false}, restartFlag{false};
std::atomic<int> quitCode{0};
}  // namespace
void pcRequestQuit(int code) {
  quitCode = code;
  quitFlag = true;
}
bool pcQuitRequested() { return quitFlag; }
int pcQuitCode() { return quitCode; }
bool pcRestartRequested() { return restartFlag; }
void EspClass::restart() {
  Serial.println("[pc] restart: starting a fresh copy");
  restartFlag = true;
  quitFlag = true;
  for (;;) Sleep(1000);  // the main thread ends the program; nothing after restart() runs
}

esp_reset_reason_t esp_reset_reason() {
  static esp_reset_reason_t r = getenv("AWAYWATCH_PC_RESTARTED") ? ESP_RST_SW : ESP_RST_POWERON;
  return r;
}

esp_err_t esp_read_mac(uint8_t *mac, esp_mac_type_t type) {
  // A made-up, fixed address ("locally administered"): the PC version has no chip of its own.
  static const uint8_t base[6] = {0x02, 0x48, 0x57, 0x50, 0x43, 0x00};
  memcpy(mac, base, 6);
  mac[5] = (uint8_t)type;
  return ESP_OK;
}

esp_err_t esp_sleep_enable_ext0_wakeup(gpio_num_t, int) { return ESP_OK; }
void esp_deep_sleep_start() {
  Serial.println("[pc] the board would switch off now (battery empty): quitting");
  pcRequestQuit(0);
  for (;;) Sleep(1000);
}

int settimeofday(const struct timeval *, const struct timezone *) {
  static bool told = false;
  if (!told) Serial.println("[pc] the clock is the PC's own: setting it here changes nothing");
  told = true;
  return 0;
}
namespace {
sntp_sync_time_cb_t sntpCb = nullptr;
}
void sntp_set_time_sync_notification_cb(sntp_sync_time_cb_t cb) { sntpCb = cb; }
// Windows keeps the PC's clock right: report a sync straight away.
void configTime(long, int, const char *, const char *, const char *) {
  struct timeval tv;
  mingw_gettimeofday(&tv, nullptr);
  if (sntpCb) sntpCb(&tv);
}

// ---------------- memory ----------------

void *heap_caps_malloc(size_t size, uint32_t) { return malloc(size); }
void *heap_caps_calloc(size_t n, size_t size, uint32_t) { return calloc(n, size); }
void *heap_caps_realloc(void *p, size_t size, uint32_t) { return realloc(p, size); }
void heap_caps_free(void *p) { free(p); }
// Numbers like a healthy board's, for the memory lines in the log and Settings > About.
unsigned heap_caps_get_free_size(uint32_t caps) { return (caps & MALLOC_CAP_SPIRAM) ? 6u << 20 : 180u << 10; }
unsigned heap_caps_get_total_size(uint32_t caps) { return (caps & MALLOC_CAP_SPIRAM) ? 8u << 20 : 320u << 10; }
unsigned heap_caps_get_minimum_free_size(uint32_t caps) { return (caps & MALLOC_CAP_SPIRAM) ? 5u << 20 : 150u << 10; }
unsigned heap_caps_get_largest_free_block(uint32_t caps) { return (caps & MALLOC_CAP_SPIRAM) ? 4u << 20 : 100u << 10; }

// ---------------- FreeRTOS ----------------

struct PcSemaphore {
  std::mutex m;
  std::condition_variable cv;
  int count = 0;
};

namespace {
std::recursive_mutex critical;
struct TaskExit {};
}  // namespace

void pcEnterCritical() { critical.lock(); }
void pcExitCritical() { critical.unlock(); }

BaseType_t xTaskCreatePinnedToCore(TaskFunction_t fn, const char *, uint32_t, void *arg, UBaseType_t,
                                   TaskHandle_t *handle, BaseType_t) {
  // Under the virtual clock the caller waits (in real time) until the task
  // first waits or ends, so where a task's first steps land is the same every
  // run (the Security log's flash mount finished at random moments before).
  auto settled = std::make_shared<std::atomic<bool>>(false);
  std::thread([fn, arg, settled] {
    if (vclock) taskSettled = settled.get();
    try {
      fn(arg);
    } catch (const TaskExit &) {
    }
    taskSettled = nullptr;
    *settled = true;
  }).detach();
  if (vclock)
    for (int i = 0; i < 5000 && !*settled; i++) Sleep(1);
  if (handle) *handle = reinterpret_cast<TaskHandle_t>(1);
  return pdPASS;
}
void vTaskDelete(TaskHandle_t t) {
  if (!t) throw TaskExit();  // the calling task ends here
}
void vTaskDelay(TickType_t ticks) { delay(ticks); }
TickType_t xTaskGetTickCount() { return millis(); }

SemaphoreHandle_t xSemaphoreCreateMutex() {
  auto *s = new PcSemaphore;
  s->count = 1;
  return s;
}
SemaphoreHandle_t xSemaphoreCreateRecursiveMutex() { return xSemaphoreCreateMutex(); }
SemaphoreHandle_t xSemaphoreCreateBinary() { return new PcSemaphore; }
BaseType_t xSemaphoreTake(SemaphoreHandle_t s, TickType_t ticks) {
  if (!s) return pdFALSE;
  std::unique_lock<std::mutex> l(s->m);
  auto ready = [s] { return s->count > 0; };
  if (ticks == portMAX_DELAY) s->cv.wait(l, ready);
  else if (!s->cv.wait_for(l, std::chrono::milliseconds(ticks), ready)) return pdFALSE;
  s->count--;
  return pdTRUE;
}
BaseType_t xSemaphoreGive(SemaphoreHandle_t s) {
  if (!s) return pdFALSE;
  {
    std::lock_guard<std::mutex> l(s->m);
    if (s->count >= 1) return pdFALSE;
    s->count++;
  }
  s->cv.notify_one();
  return pdTRUE;
}
void vSemaphoreDelete(SemaphoreHandle_t s) { delete s; }

// The PC's time zone, daylight saving included: the PC version.s clock (settings.cpp, tzOffsetSeconds).
long pcWindowsTzSeconds() {
  time_t t = time(nullptr);
  struct tm lt;
  if (localtime_s(&lt, &t)) return 0;
  return (long)(_mkgmtime(&lt) - t);
}
