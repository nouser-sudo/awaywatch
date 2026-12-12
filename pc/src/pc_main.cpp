// PC version of AwayWatch: runs the firmware's setup() and loop() on Windows,
// with the screen in the terminal and the two buttons on the keyboard.
//
//   awaywatch-pc.exe [options]
//     --mode full|compact     terminal view (default: whatever fits the window)
//     --script FILE           test script: "seconds:command" lines (as tools\hw.ps1
//                             monitor -SendFile); commands are serial commands, plus
//                             "snap NAME" (screenshot PNG), "press up|down MS", "quit"
//     --headless              no terminal view (scripts); serial output on stdout
//     --virtual-clock         time moves with the firmware's own delays (repeatable runs)
//     --fake-wifi FILE        access points from a file instead of Windows
//     --fake-ble FILE         Bluetooth adverts from a file instead of Windows
//     --data DIR              where the board's flash lives (default %USERPROFILE%\.awaywatch\pc)
//
// Keys: Up / Down = upper / lower button (hold both in games to leave),
// ":" = type a serial command (e.g. "open WiFi"), Tab = full / compact view, Esc = quit.
// WiFi and Bluetooth are the laptop's own radios; --fake-* only for repeatable tests.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <Arduino.h>
#include <atomic>
#include <string>
#include <thread>
#include <vector>
#include "pc.h"
#include "screen_pc.h"
#include "wifi_pc.h"
#include "ble_pc.h"

void setup();
void loop();


namespace {

std::string snapsDir;
bool headless = false;
bool pcHeadlessFlag() { return headless; }
HANDLE in = INVALID_HANDLE_VALUE;
DWORD oldInMode = 0;
bool haveConsoleIn = false;

void serialLine(const std::string &s) {
  std::string l = s + "\n";
  serialPcInject(l.data(), l.size());
}

// ---- the keyboard ----
bool commandMode = false;
std::string command;

void showCommand() { screenPcNotice(": " + command + "_"); }

void handleKey(const KEY_EVENT_RECORD &k) {
  WORD vk = k.wVirtualKeyCode;
  wchar_t ch = k.uChar.UnicodeChar;
  bool isUp = vk == VK_UP, isDown = vk == VK_DOWN;
  // What the terminal sends, to serial.log: terminals differ in how they report
  // a held key (repeated presses, or one press and one release).
  if (isUp || isDown || vk == VK_RETURN || ch == ':')
    Serial.printf("[pc] key %s %s%s x%u\n", isUp ? "Up" : isDown ? "Down" : vk == VK_RETURN ? "Enter" : ":",
                  k.bKeyDown ? "down" : "up", (k.dwControlKeyState & SHIFT_PRESSED) ? " +shift" : "",
                  (unsigned)k.wRepeatCount);
  // Shift + arrow: a long press (1 s), for terminals whose held keys arrive as repeated taps.
  if (!commandMode && (isUp || isDown) && (k.dwControlKeyState & SHIFT_PRESSED)) {
    if (k.bKeyDown) buttonPcLongPress(isUp);
    return;
  }
  if (!commandMode && (isUp || isDown)) {
    buttonPcSet(isUp, k.bKeyDown != 0);
    return;
  }
  if (!k.bKeyDown) return;
  if (commandMode) {
    if (vk == VK_RETURN) {
      commandMode = false;
      screenPcNotice("");
      if (!command.empty()) serialLine(command);
    } else if (vk == VK_ESCAPE) {
      commandMode = false;
      screenPcNotice("");
    } else if (vk == VK_BACK) {
      if (!command.empty()) command.pop_back();
      showCommand();
    } else if (ch >= 32 && ch < 127 && command.size() < 200) {
      command += (char)ch;
      showCommand();
    }
    return;
  }
  if (ch == ':') {
    commandMode = true;
    command.clear();
    showCommand();
  } else if (vk == VK_TAB) {
    screenPcCycleMode();
  } else if (vk == VK_ESCAPE) {
    pcRequestQuit(0);
  }
}

void keyboardLoop() {
  while (!pcQuitRequested()) {
    if (WaitForSingleObject(in, 100) != WAIT_OBJECT_0) continue;
    INPUT_RECORD recs[32];
    DWORD n = 0;
    if (!ReadConsoleInputW(in, recs, 32, &n)) break;
    for (DWORD i = 0; i < n; i++) {
      const INPUT_RECORD &r = recs[i];
      if (r.EventType == KEY_EVENT) handleKey(r.Event.KeyEvent);
      else if (r.EventType == FOCUS_EVENT && !r.Event.FocusEvent.bSetFocus) {
        buttonPcSet(true, false);  // a key let go in another window never reaches us
        buttonPcSet(false, false);
      } else if (r.EventType == WINDOW_BUFFER_SIZE_EVENT) {
        screenPcForceRedraw();
      }
    }
  }
}

BOOL WINAPI onCtrl(DWORD type) {
  if (type == CTRL_C_EVENT || type == CTRL_BREAK_EVENT || type == CTRL_CLOSE_EVENT) {
    pcRequestQuit(0);
    Sleep(type == CTRL_CLOSE_EVENT ? 500 : 0);
    return TRUE;
  }
  return FALSE;
}

// ---- test scripts ----
void scriptLoop(std::string file) {
  FILE *f = fopen(file.c_str(), "r");
  if (!f) {
    fprintf(stderr, "awaywatch-pc: can't read script %s\n", file.c_str());
    pcRequestQuit(2);
    return;
  }
  std::vector<std::pair<double, std::string>> steps;
  char buf[512];
  while (fgets(buf, sizeof buf, f)) {
    std::string s = buf;
    while (!s.empty() && (s.back() == '\n' || s.back() == '\r')) s.pop_back();
    if (s.empty() || s[0] == '#') continue;
    size_t colon = s.find(':');
    if (colon == std::string::npos) continue;
    steps.push_back({atof(s.substr(0, colon).c_str()), s.substr(colon + 1)});
  }
  fclose(f);
  for (auto &st : steps) {
    uint32_t at = (uint32_t)(st.first * 1000);
    if (millis() < at) pcVirtualHold(at);  // under the virtual clock the firmware waits here for this step
    while (!pcQuitRequested() && millis() < at) Sleep(1);
    if (pcQuitRequested()) return;
    const std::string &c = st.second;
    if (c.rfind("snap ", 0) == 0) {
      std::string path = snapsDir + "\\" + c.substr(5) + ".png";
      bool ok = screenPcSavePng(path);
      Serial.printf("[pc] snap %s%s\n", c.substr(5).c_str(), ok ? "" : ": FAILED");  // no folder: logs compare across runs
    } else if (c.rfind("press ", 0) == 0) {  // press up|down MS: a real key hold
      char which[8] = "";
      unsigned ms = 100;
      sscanf(c.c_str() + 6, "%7s %u", which, &ms);
      bool up = !strcmp(which, "up");
      buttonPcSet(up, true);
      uint32_t until = millis() + ms;
      pcVirtualHold(until);
      while (millis() < until && !pcQuitRequested()) Sleep(1);
      buttonPcSet(up, false);
    } else if (c == "quit") {
      pcRequestQuit(0);
      return;
    } else {
      serialLine(c);
    }
  }
  pcVirtualHold(UINT32_MAX);
}

void restartSelf() {
  char exe[MAX_PATH];
  GetModuleFileNameA(nullptr, exe, MAX_PATH);
  SetEnvironmentVariableA("AWAYWATCH_PC_RESTARTED", "1");
  STARTUPINFOA si = {sizeof si};
  PROCESS_INFORMATION pi;
  if (CreateProcessA(exe, GetCommandLineA(), nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
    CloseHandle(pi.hThread);
    WaitForSingleObject(pi.hProcess, INFINITE);  // keep the console until the new copy ends
    CloseHandle(pi.hProcess);
  }
}

}  // namespace

bool pcHeadless() { return pcHeadlessFlag(); }

int main(int argc, char **argv) {
  ScreenMode mode = MODE_AUTO;
  std::string script, data;
  for (int i = 1; i < argc; i++) {
    std::string a = argv[i];
    auto next = [&]() -> std::string { return i + 1 < argc ? argv[++i] : ""; };
    if (a == "--mode") {
      std::string m = next();
      mode = m == "full" ? MODE_FULL : m == "compact" ? MODE_COMPACT : MODE_AUTO;
    } else if (a == "--script") script = next();
    else if (a == "--headless") headless = true;
    else if (a == "--virtual-clock") pcSetVirtualClock(true);
    else if (a == "--fake-wifi") wifiPcSetFake(next().c_str());
    else if (a == "--fake-ble") blePcSetFake(next().c_str());
    else if (a == "--data") data = next();
    else {
      printf("AwayWatch PC version. Options: --mode full|compact, --script FILE, --headless, --virtual-clock,\n"
             "--fake-wifi FILE, --fake-ble FILE, --data DIR. See pc\\README.md.\n");
      return a == "--help" || a == "-h" ? 0 : 2;
    }
  }
  if (data.empty()) {
    const char *home = getenv("USERPROFILE");
    data = std::string(home ? home : ".") + "\\.awaywatch\\pc";
  }
  pcSetDataDir(data);
  snapsDir = pcDataPath("snaps\\.");
  snapsDir = snapsDir.substr(0, snapsDir.size() - 2);
  serialPcOpenLog();
  SetConsoleCtrlHandler(onCtrl, TRUE);

  if (headless) serialPcEcho(true);
  else if (!screenPcStartTerminal(mode)) {
    headless = true;  // no console (output redirected): run as a script would
    serialPcEcho(true);
  }
  std::thread keys, scr;
  in = GetStdHandle(STD_INPUT_HANDLE);
  if (!headless && in != INVALID_HANDLE_VALUE && GetConsoleMode(in, &oldInMode)) {
    haveConsoleIn = true;
    SetConsoleMode(in, ENABLE_EXTENDED_FLAGS | ENABLE_WINDOW_INPUT);  // no QuickEdit: a selection would freeze output
    keys = std::thread(keyboardLoop);
  }
  if (!script.empty()) scr = std::thread(scriptLoop, script);

  setup();
  while (!pcQuitRequested()) {
    loop();
    pcVirtualLoopDone();
  }

  if (haveConsoleIn) SetConsoleMode(in, oldInMode);
  screenPcStopTerminal();
  if (keys.joinable()) keys.join();
  if (scr.joinable()) scr.detach();
  if (pcRestartRequested()) restartSelf();
  fflush(stdout);
  ExitProcess((UINT)pcQuitCode());  // the firmware's background threads end with the process
}
