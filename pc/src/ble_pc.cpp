// PC version: the BLE scan classes (pc/shim/BLEDevice.h). Adverts come from
// awaywatch-ble.exe (pc/src/ble_helper.cs, Windows' passive advert watcher),
// one line each, read on a thread of their own; or from a file (--fake-ble)
// for repeatable tests. The firmware's scan_ble.cpp is used unchanged.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <BLEDevice.h>
#include <atomic>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "pc.h"
#include "screen_pc.h"
#include "ble_pc.h"

namespace {
BLEScan scan;
bool initialized = false;
std::atomic<BLEAdvertisedDeviceCallbacks *> callbacks{nullptr};
std::atomic<bool> wanted{false};  // the firmware's scanner is running
std::string fakeFile;
std::thread reader;
HANDLE job = nullptr, childOut = nullptr;
[[maybe_unused]] HANDLE childIn = nullptr;  // held open: the helper ends when its input closes

int hexv(char c) {
  if (c >= '0' && c <= '9') return c - '0';
  if (c >= 'a' && c <= 'f') return c - 'a' + 10;
  if (c >= 'A' && c <= 'F') return c - 'A' + 10;
  return -1;
}

// "A <addr12> <type> <rssi> <payload hex>"
void handleLine(const std::string &line) {
  if (line.size() > 2 && line[0] == 'S') {
    std::string why = line.substr(2);
    Serial.printf("[pc] Bluetooth watcher stopped: %s\n", why.c_str());
    if (why.find("RadioNotAvailable") != std::string::npos || why.find("Disabled") != std::string::npos)
      screenPcNotice("Bluetooth is off: switch it on in Windows' quick settings");
    else if (why.find("Success") == std::string::npos)
      screenPcNotice("Bluetooth: Windows stopped the scan (" + why + ")");
    return;
  }
  if (line.size() > 2 && line[0] == 'R') {
    Serial.printf("[pc] Bluetooth watcher: %s\n", line.c_str() + 2);
    return;
  }
  if (line.size() < 20 || line[0] != 'A' || !wanted) return;
  char addrHex[13] = {0};
  int type = 0, rssi = 0, used = 0;
  if (sscanf(line.c_str(), "A %12s %d %d %n", addrHex, &type, &rssi, &used) < 3) return;
  uint8_t addr[6];
  for (int i = 0; i < 6; i++) {
    int hi = hexv(addrHex[i * 2]), lo = hexv(addrHex[i * 2 + 1]);
    if (hi < 0 || lo < 0) return;
    addr[i] = (uint8_t)(hi << 4 | lo);  // most significant byte first, as the ESP32 keeps it
  }
  uint8_t payload[255];
  size_t n = 0;
  for (size_t i = used; i + 1 < line.size() && n < sizeof payload; i += 2) {
    int hi = hexv(line[i]), lo = hexv(line[i + 1]);
    if (hi < 0 || lo < 0) break;
    payload[n++] = (uint8_t)(hi << 4 | lo);
  }
  BLEAdvertisedDeviceCallbacks *cb = callbacks;
  if (cb) cb->onResult(BLEAdvertisedDevice(addr, (uint8_t)(type ? 1 : 0), rssi, payload, n));  // no lock held here
}

void readHelper() {
  std::string line;
  char buf[4096];
  DWORD got;
  while (ReadFile(childOut, buf, sizeof buf, &got, nullptr) && got) {
    for (DWORD i = 0; i < got; i++) {
      if (buf[i] == '\n') {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        handleLine(line);
        line.clear();
      } else if (line.size() < 1024) {
        line += buf[i];
      }
    }
  }
  Serial.println("[pc] Bluetooth helper ended");
}

// Replays the file's adverts, one line every 50 ms, round and round.
void readFake() {
  std::vector<std::string> lines;
  FILE *f = fopen(fakeFile.c_str(), "r");
  if (!f) {
    Serial.printf("[pc] --fake-ble: can't read %s\n", fakeFile.c_str());
    return;
  }
  char buf[1100];
  while (fgets(buf, sizeof buf, f)) {
    std::string s = buf;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    if (!s.empty() && s[0] == 'A') lines.push_back(s);
  }
  fclose(f);
  for (size_t i = 0; !lines.empty() && !pcQuitRequested(); i = (i + 1) % lines.size()) {
    handleLine(lines[i]);
    delay(50);
  }
}

bool startHelper() {
  char exe[MAX_PATH];
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  std::string path = exe;
  path = path.substr(0, path.find_last_of("\\/")) + "\\awaywatch-ble.exe";
  SECURITY_ATTRIBUTES sa = {sizeof sa, nullptr, TRUE};
  HANDLE outRead, outWrite, inRead, inWrite;
  if (!CreatePipe(&outRead, &outWrite, &sa, 0) || !CreatePipe(&inRead, &inWrite, &sa, 0)) return false;
  SetHandleInformation(outRead, HANDLE_FLAG_INHERIT, 0);
  SetHandleInformation(inWrite, HANDLE_FLAG_INHERIT, 0);
  STARTUPINFOA si = {sizeof si};
  si.dwFlags = STARTF_USESTDHANDLES;
  si.hStdOutput = outWrite;
  si.hStdError = outWrite;
  si.hStdInput = inRead;
  PROCESS_INFORMATION pi;
  std::string cmd = "\"" + path + "\"";
  if (!CreateProcessA(path.c_str(), &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW | CREATE_SUSPENDED, nullptr,
                      nullptr, &si, &pi)) {
    Serial.printf("[pc] can't start %s (error %lu)\n", path.c_str(), GetLastError());
    screenPcNotice("Bluetooth: awaywatch-ble.exe is missing (run pc\\build.ps1)");
    return false;
  }
  // A job that ends with this program: the helper never outlives it, even after a crash.
  job = CreateJobObjectA(nullptr, nullptr);
  JOBOBJECT_EXTENDED_LIMIT_INFORMATION lim = {};
  lim.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
  SetInformationJobObject(job, JobObjectExtendedLimitInformation, &lim, sizeof lim);
  AssignProcessToJobObject(job, pi.hProcess);
  ResumeThread(pi.hThread);
  CloseHandle(pi.hThread);
  CloseHandle(pi.hProcess);
  CloseHandle(outWrite);
  CloseHandle(inRead);
  childOut = outRead;
  childIn = inWrite;
  Serial.println("[pc] Bluetooth: listening through Windows (passive)");
  return true;
}
}  // namespace

void blePcSetFake(const char *file) { fakeFile = file ? file : ""; }

void BLEDevice::init(const std::string &) {
  if (initialized) return;
  initialized = true;
  if (!fakeFile.empty()) reader = std::thread(readFake);
  else if (startHelper()) reader = std::thread(readHelper);
  if (reader.joinable()) reader.detach();
}
BLEScan *BLEDevice::getScan() { return &scan; }
bool BLEDevice::getInitialized() { return initialized; }

void BLEScan::setAdvertisedDeviceCallbacks(BLEAdvertisedDeviceCallbacks *cb, bool, bool) { callbacks = cb; }
void BLEScan::setActiveScan(bool active) {
  if (active) Serial.println("[pc] an active Bluetooth scan was asked for: the PC version only listens");
}
bool BLEScan::start(uint32_t, void (*)(BLEScanResults), bool) {
  wanted = true;
  return true;
}
void BLEScan::stop() { wanted = false; }
