// PC version: shows the board's 320 x 170 screen in a terminal with 24-bit
// colour block characters, redrawing only the cells that changed.
//   full:    one cell = 1 x 2 pixels (upper half block), 320 x 85 cells
//   compact: one cell = 2 x 3 pixels (sextants, two colours per cell), 160 x 57
// The mode follows the window size unless chosen (Tab switches).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include "screen_pc.h"
#include <atomic>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <chrono>
#include <algorithm>
#include <vector>
#include <cstring>
#include <cstdio>
#include <cmath>

namespace {

constexpr int W = 320, H = 170;
constexpr int HELP_H = 18;  // the key help under the screen: two lines of the board's 6 x 8 font

std::mutex mtx;               // guards panel, notice, serialLine
uint16_t panel[H][W];         // what the LCD shows now, RGB565 (normal byte order)
std::atomic<uint32_t> backlight{0};
std::atomic<uint8_t> rotation{1};
std::atomic<bool> dirty{true};
std::string notice, serialLine, status;  // status: a lasting label, until cleared
std::chrono::steady_clock::time_point noticeAt;  // notices clear after 8 s (a typed command stays)
std::atomic<bool> forceAll{false};               // redraw every cell (the window changed size)
std::condition_variable wake;


// ---- the terminal ----
HANDLE out = INVALID_HANDLE_VALUE;
DWORD oldOutMode = 0;
UINT oldCp = 0;
std::atomic<bool> running{false};
std::thread renderThread;
ScreenMode wanted = MODE_AUTO;

struct Cell {
  uint32_t ch = 0;  // code point
  uint32_t fg = 0xFFFFFFFF, bg = 0xFFFFFFFF;  // 0xRRGGBB
  bool operator!=(const Cell &o) const { return ch != o.ch || fg != o.fg || bg != o.bg; }
};
std::vector<Cell> shown;  // what the terminal shows now
int shownCols = 0, shownRows = 0;
ScreenMode shownMode = MODE_AUTO;

uint32_t rgb(uint16_t c, float k) {
  int r = ((c >> 11) & 31) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
  r = (int)(r * k + 0.5f);
  g = (int)(g * k + 0.5f);
  b = (int)(b * k + 0.5f);
  return (uint32_t)(r << 16 | g << 8 | b);
}

void putUtf8(std::string &s, uint32_t cp) {
  if (cp < 0x80) s += (char)cp;
  else if (cp < 0x800) {
    s += (char)(0xC0 | (cp >> 6));
    s += (char)(0x80 | (cp & 0x3F));
  } else if (cp < 0x10000) {
    s += (char)(0xE0 | (cp >> 12));
    s += (char)(0x80 | ((cp >> 6) & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
  } else {
    s += (char)(0xF0 | (cp >> 18));
    s += (char)(0x80 | ((cp >> 12) & 0x3F));
    s += (char)(0x80 | ((cp >> 6) & 0x3F));
    s += (char)(0x80 | (cp & 0x3F));
  }
}

void writeOut(const std::string &s) {
  DWORD n;
  const char *p = s.data();
  size_t left = s.size();
  while (left) {
    DWORD chunk = (DWORD)std::min<size_t>(left, 1 << 20);
    if (!WriteFile(out, p, chunk, &n, nullptr) || !n) break;
    p += n;
    left -= n;
  }
}

// Sextant for a 2 x 3 pattern: bit 0 top-left, 1 top-right, 2 middle-left,
// 3 middle-right, 4 bottom-left, 5 bottom-right. Unicode's sextant block
// (U+1FB00) leaves out the four patterns that already exist as block elements.
uint32_t sextant(int p) {
  switch (p) {
    case 0: return ' ';
    case 21: return 0x258C;  // left half
    case 42: return 0x2590;  // right half
    case 63: return 0x2588;  // full block
  }
  return 0x1FB00 + p - 1 - (p > 21) - (p > 42);
}

int dist2(uint32_t a, uint32_t b) {
  int dr = (int)(a >> 16) - (int)(b >> 16), dg = (int)((a >> 8) & 255) - (int)((b >> 8) & 255),
      db = (int)(a & 255) - (int)(b & 255);
  return dr * dr * 3 + dg * dg * 4 + db * db * 2;
}

uint32_t average(const uint32_t *px, int mask, bool in, int n) {
  int r = 0, g = 0, b = 0, k = 0;
  for (int i = 0; i < n; i++)
    if (((mask >> i) & 1) == (in ? 1 : 0)) {
      r += px[i] >> 16;
      g += (px[i] >> 8) & 255;
      b += px[i] & 255;
      k++;
    }
  if (!k) return 0;
  return (uint32_t)((r / k) << 16 | (g / k) << 8 | (b / k));
}

ScreenMode pickMode(int cols, int rows) {
  if (wanted != MODE_AUTO) return wanted;
  return (cols >= W && rows >= (H + HELP_H + 1) / 2) ? MODE_FULL : MODE_COMPACT;
}

// The key help, drawn in pixels like the screen so it grows with it. A notice
// (a typed command, "Companion connected") takes the second line.
void drawHelp(uint16_t px[HELP_H][W]) {
  std::string n, st;
  {
    std::lock_guard<std::mutex> l(mtx);
    n = notice;
    st = status;
  }
  for (int y = 0; y < HELP_H; y++)
    for (int x = 0; x < W; x++) px[y][x] = 0x18E3;  // dark grey
  pcGlcdText(&px[0][0], W, HELP_H, 2, 1, "Up: next page  Shift+Up: menu/back  Tab: size", 0xFFFF);
  if (n.empty() && !st.empty()) {
    // The status in cyan, then the keys that still fit.
    pcGlcdText(&px[0][0], W, HELP_H, 2, 10, st.c_str(), 0x07FF);
    int x = 2 + 6 * ((int)st.size() + 2);
    if (x + 6 * 34 <= W) pcGlcdText(&px[0][0], W, HELP_H, x, 10, "Down: scroll  : command  Esc: quit", 0xC618);
  } else if (n.empty()) {
    pcGlcdText(&px[0][0], W, HELP_H, 2, 10, "Down: scroll  Shift+Down: hold  : command  Esc: quit", 0xC618);
  } else {
    for (char &c : n)
      if ((unsigned char)c < 32 || (unsigned char)c > 126) c = ' ';
    if (n.size() > 52) n.resize(52);
    pcGlcdText(&px[0][0], W, HELP_H, 2, 10, n.c_str(), 0xFFE0);  // yellow
  }
}

void render() {
  CONSOLE_SCREEN_BUFFER_INFO info;
  if (!GetConsoleScreenBufferInfo(out, &info)) return;
  int cols = info.srWindow.Right - info.srWindow.Left + 1;
  int rows = info.srWindow.Bottom - info.srWindow.Top + 1;
  ScreenMode mode = pickMode(cols, rows);
  int cw = mode == MODE_FULL ? 1 : 2, chh = mode == MODE_FULL ? 2 : 3;
  constexpr int TH = H + HELP_H;  // the screen and the key help under it
  int gridC = W / cw, gridR = (TH + chh - 1) / chh;

  std::string o;
  o.reserve(1 << 16);
  if (forceAll.exchange(false) || cols != shownCols || rows != shownRows || mode != shownMode) {
    shownCols = cols;
    shownRows = rows;
    shownMode = mode;
    shown.assign((size_t)gridC * gridR, Cell());
    o += "\x1b[0m\x1b[2J";
  }
  if (cols < gridC || rows < gridR) {
    char msg[200];
    snprintf(msg, sizeof msg,
             "\x1b[0m\x1b[H\x1b[2JThe window is %dx%d; the screen needs %dx%d.\r\n"
             "Make the window bigger or zoom out (Ctrl + minus), or press Tab.",
             cols, rows, gridC, gridR);
    writeOut(msg);
    shown.assign((size_t)gridC * gridR, Cell());
    return;
  }

  // Brightness: the backlight's PWM duty, eased so the dimmest levels stay readable.
  uint32_t duty = backlight;
  float k = duty == 0 ? 0.0f : 0.35f + 0.65f * powf(std::min<uint32_t>(duty, 255) / 255.0f, 1 / 1.8f);

  static uint16_t snap[TH][W];
  {
    std::lock_guard<std::mutex> l(mtx);
    memcpy(snap, panel, sizeof panel);
  }
  drawHelp(&snap[H]);
  auto shade = [&](int y, int x) { return rgb(snap[y][x], y < H ? k : 1.0f); };  // the backlight dims the screen only

  uint32_t curFg = 0xFFFFFFFF, curBg = 0xFFFFFFFF;
  int curR = -1, curC = -1;
  for (int r = 0; r < gridR; r++) {
    for (int c = 0; c < gridC; c++) {
      Cell cell;
      if (mode == MODE_FULL) {
        uint32_t top = shade(r * 2, c);
        uint32_t bot = r * 2 + 1 < TH ? shade(r * 2 + 1, c) : 0;
        if (top == bot) cell = {' ', top, top};
        else cell = {0x2580, top, bot};
      } else {
        uint32_t px[6];
        for (int i = 0; i < 6; i++) {
          int x = c * 2 + (i & 1), y = r * 3 + i / 2;
          px[i] = y < TH ? shade(y, x) : 0;
        }
        // Two colours: split the six pixels around the two most different ones.
        int a = 0, b = 0, best = -1;
        for (int i = 0; i < 6; i++)
          for (int j = i + 1; j < 6; j++) {
            int d = dist2(px[i], px[j]);
            if (d > best) best = d, a = i, b = j;
          }
        if (best == 0) cell = {' ', px[0], px[0]};
        else {
          int mask = 0;
          for (int i = 0; i < 6; i++)
            if (dist2(px[i], px[b]) < dist2(px[i], px[a])) mask |= 1 << i;
          uint32_t fg = average(px, mask, true, 6), bg = average(px, mask, false, 6);
          cell = {sextant(mask), fg, bg};
        }
      }
      Cell &was = shown[(size_t)r * gridC + c];
      if (!(cell != was)) continue;
      was = cell;
      if (r != curR || c != curC) {
        char mv[24];
        snprintf(mv, sizeof mv, "\x1b[%d;%dH", r + 1, c + 1);
        o += mv;
      }
      if (cell.fg != curFg) {
        char sg[32];
        snprintf(sg, sizeof sg, "\x1b[38;2;%u;%u;%um", cell.fg >> 16, (cell.fg >> 8) & 255, cell.fg & 255);
        o += sg;
        curFg = cell.fg;
      }
      if (cell.bg != curBg) {
        char sg[32];
        snprintf(sg, sizeof sg, "\x1b[48;2;%u;%u;%um", cell.bg >> 16, (cell.bg >> 8) & 255, cell.bg & 255);
        o += sg;
        curBg = cell.bg;
      }
      putUtf8(o, cell.ch);
      curR = r;
      curC = c + 1;
    }
  }
  if (!o.empty()) o += "\x1b[0m";
  // Synchronized output: the terminal shows the whole frame at once (ignored where unsupported).
  if (!o.empty()) writeOut("\x1b[?2026h" + o + "\x1b[?2026l");
}

void renderLoop() {
  auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);
  while (running) {
    {
      std::unique_lock<std::mutex> l(mtx);
      wake.wait_for(l, std::chrono::milliseconds(200), [] { return dirty.load() || !running; });
    }
    if (!running) break;
    auto now = std::chrono::steady_clock::now();
    {
      std::lock_guard<std::mutex> l(mtx);
      if (!notice.empty() && notice[0] != ':' && now - noticeAt > std::chrono::seconds(8)) {
        notice.clear();
        dirty = true;
      }
    }
    if (!dirty) continue;
    auto since = now - last;
    if (since < std::chrono::milliseconds(33)) std::this_thread::sleep_for(std::chrono::milliseconds(33) - since);
    dirty = false;
    last = std::chrono::steady_clock::now();
    render();
  }
}

// ---- PNG (uncompressed deflate), for test snapshots ----
uint32_t crcTable[256];
uint32_t crc32(const uint8_t *p, size_t n, uint32_t c = 0xFFFFFFFF) {
  if (!crcTable[1])
    for (uint32_t i = 0; i < 256; i++) {
      uint32_t v = i;
      for (int k = 0; k < 8; k++) v = (v & 1) ? 0xEDB88320 ^ (v >> 1) : v >> 1;
      crcTable[i] = v;
    }
  while (n--) c = crcTable[(c ^ *p++) & 255] ^ (c >> 8);
  return c;
}
void be32(std::vector<uint8_t> &v, uint32_t x) {
  v.push_back(x >> 24);
  v.push_back(x >> 16);
  v.push_back(x >> 8);
  v.push_back(x);
}
void chunk(std::vector<uint8_t> &png, const char *type, const std::vector<uint8_t> &data) {
  be32(png, (uint32_t)data.size());
  size_t at = png.size();
  png.insert(png.end(), type, type + 4);
  png.insert(png.end(), data.begin(), data.end());
  be32(png, crc32(&png[at], png.size() - at) ^ 0xFFFFFFFF);
}

}  // namespace

// ---------------- the LCD ----------------

void screenPcBegin() {
  std::lock_guard<std::mutex> l(mtx);
  memset(panel, 0, sizeof panel);
  dirty = true;
}

void screenPcSetRotation(uint8_t r) { rotation = r; }
bool screenPcFlipped() { return rotation == 3; }

void screenPcFill(uint16_t color) {
  {
    std::lock_guard<std::mutex> l(mtx);
    for (auto &row : panel)
      for (auto &p : row) p = color;
  }
  dirty = true;
  wake.notify_one();
}

void screenPcPushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *data, bool swap) {
  {
    std::lock_guard<std::mutex> l(mtx);
    for (int32_t j = 0; j < h; j++) {
      int32_t py = y + j;
      if (py < 0 || py >= H) continue;
      for (int32_t i = 0; i < w; i++) {
        int32_t px = x + i;
        if (px < 0 || px >= W) continue;
        uint16_t c = data[j * w + i];
        panel[py][px] = swap ? c : (uint16_t)((c >> 8) | (c << 8));
      }
    }
  }
  dirty = true;
  wake.notify_one();
}

void screenPcBacklight(uint32_t duty) {
  if (backlight.exchange(duty) != duty) {
    dirty = true;
    wake.notify_one();
  }
}

// ---------------- the terminal ----------------

bool screenPcStartTerminal(ScreenMode mode) {
  out = GetStdHandle(STD_OUTPUT_HANDLE);
  if (out == INVALID_HANDLE_VALUE || !GetConsoleMode(out, &oldOutMode)) return false;
  wanted = mode;
  oldCp = GetConsoleOutputCP();
  SetConsoleOutputCP(CP_UTF8);
  SetConsoleMode(out, oldOutMode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | ENABLE_PROCESSED_OUTPUT |
                          DISABLE_NEWLINE_AUTO_RETURN);
  writeOut("\x1b[?1049h\x1b[?25l\x1b[0m\x1b[2J");
  running = true;
  renderThread = std::thread(renderLoop);
  return true;
}

void screenPcForceRedraw() {
  forceAll = true;
  dirty = true;
  wake.notify_one();
}

void screenPcCycleMode() {
  wanted = wanted == MODE_FULL ? MODE_COMPACT : MODE_FULL;
  dirty = true;
  wake.notify_one();
}

void screenPcStopTerminal() {
  if (!running) return;
  running = false;
  wake.notify_one();
  if (renderThread.joinable()) renderThread.join();
  writeOut("\x1b[0m\x1b[2J\x1b[?25h\x1b[?1049l");
  SetConsoleMode(out, oldOutMode);
  if (oldCp) SetConsoleOutputCP(oldCp);
}

void screenPcNotice(const std::string &text) {
  {
    std::lock_guard<std::mutex> l(mtx);
    noticeAt = std::chrono::steady_clock::now();
    if (notice == text) return;
    notice = text;
  }
  dirty = true;
  wake.notify_one();
}

void screenPcStatus(const std::string &text) {
  {
    std::lock_guard<std::mutex> l(mtx);
    if (status == text) return;
    status = text;
  }
  dirty = true;
  wake.notify_one();
}

void screenPcClearNotice(const std::string &prefix) {
  {
    std::lock_guard<std::mutex> l(mtx);
    if (notice.empty() || notice.compare(0, prefix.size(), prefix)) return;
    notice.clear();
  }
  dirty = true;
  wake.notify_one();
}

void screenPcSerialLine(const std::string &line) {
  {
    std::lock_guard<std::mutex> l(mtx);
    serialLine = line;
  }
  dirty = true;
  wake.notify_one();
}

bool screenPcSavePng(const std::string &path) {
  static uint16_t snap[H][W];
  {
    std::lock_guard<std::mutex> l(mtx);
    memcpy(snap, panel, sizeof snap);
  }
  std::vector<uint8_t> raw;
  raw.reserve((W * 3 + 1) * H);
  for (int y = 0; y < H; y++) {
    raw.push_back(0);  // filter: none
    for (int x = 0; x < W; x++) {
      uint32_t c = rgb(snap[y][x], 1.0f);
      raw.push_back(c >> 16);
      raw.push_back(c >> 8);
      raw.push_back(c);
    }
  }
  std::vector<uint8_t> z = {0x78, 0x01};  // zlib header; deflate "stored" blocks follow
  size_t pos = 0;
  while (pos < raw.size()) {
    size_t n = std::min<size_t>(65535, raw.size() - pos);
    z.push_back(pos + n == raw.size() ? 1 : 0);
    z.push_back(n & 255);
    z.push_back(n >> 8);
    z.push_back(~n & 255);
    z.push_back((~n >> 8) & 255);
    z.insert(z.end(), raw.begin() + pos, raw.begin() + pos + n);
    pos += n;
  }
  uint32_t a = 1, b = 0;
  for (uint8_t v : raw) {
    a = (a + v) % 65521;
    b = (b + a) % 65521;
  }
  be32(z, (b << 16) | a);
  std::vector<uint8_t> png = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n'};
  std::vector<uint8_t> ihdr;
  be32(ihdr, W);
  be32(ihdr, H);
  ihdr.insert(ihdr.end(), {8, 2, 0, 0, 0});  // 8-bit RGB
  chunk(png, "IHDR", ihdr);
  chunk(png, "IDAT", z);
  chunk(png, "IEND", {});
  FILE *f = fopen(path.c_str(), "wb");
  if (!f) return false;
  fwrite(png.data(), 1, png.size(), f);
  fclose(f);
  return true;
}

// ---------------- the buttons ----------------

// A press counts as held for at least 60 ms, so a quick tap (key down and up
// read together) is never shorter than a pass of the firmware's loop.
namespace {
struct Button {
  std::atomic<bool> down{false};
  std::atomic<int64_t> downAtMs{0};
  std::atomic<int64_t> longUntilMs{0};  // Shift + arrow: held until then
  bool held() const {
    if (down) return true;
    int64_t now = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count();
    return now - downAtMs.load() < 60 || now < longUntilMs.load();
  }
};
Button upperBtn, lowerBtn;
}  // namespace
bool buttonPcUpperHeld() { return upperBtn.held(); }
bool buttonPcLowerHeld() { return lowerBtn.held(); }
void buttonPcLongPress(bool upper) {
  Button &b = upper ? upperBtn : lowerBtn;
  b.longUntilMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                      std::chrono::steady_clock::now().time_since_epoch()).count() + 1000;
}
void buttonPcSet(bool upper, bool down) {
  Button &b = upper ? upperBtn : lowerBtn;
  if (down && !b.down)
    b.downAtMs = std::chrono::duration_cast<std::chrono::milliseconds>(
                     std::chrono::steady_clock::now().time_since_epoch()).count();
  b.down = down;
}
