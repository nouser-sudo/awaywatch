#pragma once
// PC version: the parts of TFT_eSPI 2.5.43 the firmware uses. Pages draw into
// one 16-bit sprite (the frame); pushSprite() hands it to the PC screen
// (pc/src/screen_pc.cpp). Text uses TFT_eSPI's own font files and the same
// glyph and alignment rules, so layouts match the board pixel for pixel.
#include <Arduino.h>

// display.h checks that TFT_eSPI is set up for the T-Display-S3 (Setup206).
#define TFT_PARALLEL_8_BIT
#define ST7789_DRIVER
#define TFT_WIDTH 170
#define TFT_HEIGHT 320

#define TL_DATUM 0
#define TC_DATUM 1
#define TR_DATUM 2
#define ML_DATUM 3
#define CL_DATUM 3
#define MC_DATUM 4
#define CC_DATUM 4
#define MR_DATUM 5
#define CR_DATUM 5
#define BL_DATUM 6
#define BC_DATUM 7
#define BR_DATUM 8
#define L_BASELINE 9
#define C_BASELINE 10
#define R_BASELINE 11

#define TFT_BLACK 0x0000
#define TFT_NAVY 0x000F
#define TFT_DARKGREEN 0x03E0
#define TFT_DARKCYAN 0x03EF
#define TFT_MAROON 0x7800
#define TFT_PURPLE 0x780F
#define TFT_OLIVE 0x7BE0
#define TFT_LIGHTGREY 0xD69A
#define TFT_DARKGREY 0x7BEF
#define TFT_BLUE 0x001F
#define TFT_GREEN 0x07E0
#define TFT_CYAN 0x07FF
#define TFT_RED 0xF800
#define TFT_MAGENTA 0xF81F
#define TFT_YELLOW 0xFFE0
#define TFT_WHITE 0xFFFF
#define TFT_ORANGE 0xFDA0
#define TFT_GREENYELLOW 0xB7E0
#define TFT_PINK 0xFE19
#define TFT_BROWN 0x9A60
#define TFT_GOLD 0xFEA0
#define TFT_SILVER 0xC618
#define TFT_SKYBLUE 0x867D
#define TFT_VIOLET 0x915C
#define TFT_TRANSPARENT 0x0120

// The LCD itself: 170 x 320, shown on the PC screen.
class TFT_eSPI {
 public:
  TFT_eSPI(int16_t w = TFT_WIDTH, int16_t h = TFT_HEIGHT) { (void)w; (void)h; }
  void init();
  void begin() { init(); }
  void setRotation(uint8_t r);
  uint8_t getRotation() const { return rotation_; }
  int16_t width() const { return (rotation_ & 1) ? TFT_HEIGHT : TFT_WIDTH; }
  int16_t height() const { return (rotation_ & 1) ? TFT_WIDTH : TFT_HEIGHT; }
  void fillScreen(uint32_t color);
  // data: RGB565, byte-swapped when swapBytes is off (as the sprite stores it).
  void pushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *data);
  void setSwapBytes(bool s) { swap_ = s; }
  bool getSwapBytes() const { return swap_; }
  uint16_t color565(uint8_t r, uint8_t g, uint8_t b) const {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  }

 private:
  uint8_t rotation_ = 0;
  bool swap_ = false;
};

class TFT_eSprite {
 public:
  explicit TFT_eSprite(TFT_eSPI *tft) : tft_(tft) {}
  ~TFT_eSprite() { deleteSprite(); }
  void *setColorDepth(int8_t b) { (void)b; return buf_; }
  void *createSprite(int16_t w, int16_t h, uint8_t frames = 1);
  void deleteSprite();
  bool created() const { return buf_ != nullptr; }
  void *getPointer() { return buf_; }
  int16_t width() const { return w_; }
  int16_t height() const { return h_; }
  void pushSprite(int32_t x, int32_t y);

  void fillSprite(uint32_t color) { fillRect(0, 0, w_, h_, color); }
  void fillScreen(uint32_t color) { fillSprite(color); }
  void drawPixel(int32_t x, int32_t y, uint32_t color);
  uint16_t readPixel(int32_t x, int32_t y) const;
  void drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color);
  void drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color);
  void fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
  void drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color);
  void drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color);
  void drawCircle(int32_t x0, int32_t y0, int32_t r, uint32_t color);
  void fillCircle(int32_t x0, int32_t y0, int32_t r, uint32_t color);
  void drawEllipse(int16_t x0, int16_t y0, int32_t rx, int32_t ry, uint16_t color);
  void fillEllipse(int16_t x0, int16_t y0, int32_t rx, int32_t ry, uint16_t color);
  void drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color);
  void fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color);
  void drawTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color);
  void fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2, uint32_t color);
  void pushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *data);

  void setTextFont(uint8_t f) { font_ = (f >= 1 && f <= 8) ? f : 1; }
  uint8_t getTextFont() const { return font_; }
  void setTextSize(uint8_t s) { size_ = s ? s : 1; }
  void setTextColor(uint16_t c) { fg_ = bg_ = c; }
  void setTextColor(uint16_t c, uint16_t b, bool fillbg = false) { (void)fillbg; fg_ = c; bg_ = b; }
  void setTextDatum(uint8_t d) { datum_ = d; }
  uint8_t getTextDatum() const { return datum_; }
  void setTextPadding(uint16_t w) { padX_ = w; }
  void setTextWrap(bool, bool = false) {}
  int16_t textWidth(const char *s) const { return textWidth(s, font_); }
  int16_t textWidth(const char *s, uint8_t font) const;
  int16_t textWidth(const String &s) const { return textWidth(s.c_str()); }
  int16_t fontHeight() const { return fontHeight(font_); }
  int16_t fontHeight(uint8_t font) const;
  int16_t drawString(const char *s, int32_t x, int32_t y) { return drawString(s, x, y, font_); }
  int16_t drawString(const char *s, int32_t x, int32_t y, uint8_t font);
  int16_t drawString(const String &s, int32_t x, int32_t y) { return drawString(s.c_str(), x, y, font_); }
  int16_t drawString(const String &s, int32_t x, int32_t y, uint8_t font) { return drawString(s.c_str(), x, y, font); }
  int16_t drawCentreString(const char *s, int32_t x, int32_t y, uint8_t font);
  int16_t drawRightString(const char *s, int32_t x, int32_t y, uint8_t font);
  int16_t drawNumber(long n, int32_t x, int32_t y) {
    char b[16];
    snprintf(b, sizeof b, "%ld", n);
    return drawString(b, x, y);
  }
  int16_t drawChar(uint16_t c, int32_t x, int32_t y, uint8_t font);
  uint16_t color565(uint8_t r, uint8_t g, uint8_t b) const {
    return ((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3);
  }

 private:
  void glcdChar(int32_t x, int32_t y, uint8_t c);
  void put(int32_t x, int32_t y, uint16_t sw) {  // sw: colour already byte-swapped
    if (x >= 0 && y >= 0 && x < w_ && y < h_) buf_[y * w_ + x] = sw;
  }
  static uint16_t swapped(uint32_t c) { return (uint16_t)(((c & 0xFF) << 8) | ((c >> 8) & 0xFF)); }
  void circleHelper(int32_t x0, int32_t y0, int32_t r, uint8_t corner, uint32_t color);
  void fillCircleHelper(int32_t x0, int32_t y0, int32_t r, uint8_t corner, int32_t delta, uint32_t color);

  [[maybe_unused]] TFT_eSPI *tft_;
  uint16_t *buf_ = nullptr;
  int16_t w_ = 0, h_ = 0;
  uint8_t font_ = 1, size_ = 1, datum_ = TL_DATUM;
  uint16_t fg_ = TFT_WHITE, bg_ = TFT_WHITE, padX_ = 0;
};
