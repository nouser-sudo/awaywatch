// PC version: TFT_eSPI's drawing, rebuilt for the PC (see pc/shim/TFT_eSPI.h).
// The shapes and the text follow TFT_eSPI 2.5.43's own algorithms (TFT_eSPI.cpp,
// Extensions/Sprite.cpp) so that every page looks the same as on the board.
#include <TFT_eSPI.h>
#include "screen_pc.h"

// TFT_eSPI's built-in fonts, straight from the library.
#include <Fonts/glcdfont.c>
#include <Fonts/Font16.h>
#include <Fonts/Font32rle.h>
#include <Fonts/Font64rle.h>
#include <Fonts/Font7srle.h>
#include <Fonts/Font72rle.h>

namespace {
struct FontInfo {
  const unsigned char *const *chartbl;
  const unsigned char *widthtbl;
  uint8_t height, baseline;
};
const unsigned char widtbl_null[1] = {0};
const FontInfo FONTS[9] = {
    {nullptr, widtbl_null, 0, 0},
    {nullptr, widtbl_null, 8, 7},  // font 1: GLCD, 6 x 8
    {chrtbl_f16, widtbl_f16, chr_hgt_f16, baseline_f16},
    {nullptr, widtbl_null, 0, 0},
    {chrtbl_f32, widtbl_f32, chr_hgt_f32, baseline_f32},
    {nullptr, widtbl_null, 0, 0},
    {chrtbl_f64, widtbl_f64, chr_hgt_f64, baseline_f64},
    {chrtbl_f7s, widtbl_f7s, chr_hgt_f7s, baseline_f7s},
    {chrtbl_f72, widtbl_f72, chr_hgt_f72, baseline_f72},
};

// TFT_eSPI decodes UTF-8 before drawing (its _utf8 setting is on by default).
uint16_t decodeUtf8(const uint8_t *s, uint16_t &i, uint16_t len) {
  uint16_t c = s[i++];
  if ((c & 0x80) == 0x00) return c;
  if ((c & 0xE0) == 0xC0 && i < len) return ((c & 0x1F) << 6) | (s[i++] & 0x3F);
  if ((c & 0xF0) == 0xE0 && i + 1 < len) {
    c = ((c & 0x0F) << 12) | ((s[i] & 0x3F) << 6) | (s[i + 1] & 0x3F);
    i += 2;
    return c;
  }
  if ((c & 0xF8) == 0xF0 && i + 2 < len) {
    i += 3;
    return 0;
  }
  return c;
}
}  // namespace

// ---------------- the LCD ----------------

void TFT_eSPI::init() { screenPcBegin(); }
void TFT_eSPI::setRotation(uint8_t r) {
  rotation_ = r & 3;
  screenPcSetRotation(rotation_);
}
void TFT_eSPI::fillScreen(uint32_t color) { screenPcFill((uint16_t)color); }
void TFT_eSPI::pushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *data) {
  screenPcPushImage(x, y, w, h, data, swap_);
}

// ---------------- the sprite ----------------

void *TFT_eSprite::createSprite(int16_t w, int16_t h, uint8_t) {
  if (buf_) return buf_;
  buf_ = (uint16_t *)calloc((size_t)w * h, 2);
  if (buf_) {
    w_ = w;
    h_ = h;
  }
  return buf_;
}

void TFT_eSprite::deleteSprite() {
  free(buf_);
  buf_ = nullptr;
  w_ = h_ = 0;
}

void TFT_eSprite::pushSprite(int32_t x, int32_t y) {
  if (buf_) screenPcPushImage(x, y, w_, h_, buf_, false);
}

void TFT_eSprite::drawPixel(int32_t x, int32_t y, uint32_t color) { put(x, y, swapped(color)); }

uint16_t TFT_eSprite::readPixel(int32_t x, int32_t y) const {
  if (!buf_ || x < 0 || y < 0 || x >= w_ || y >= h_) return 0xFFFF;
  uint16_t c = buf_[y * w_ + x];
  return (uint16_t)((c >> 8) | (c << 8));
}

void TFT_eSprite::fillRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
  if (!buf_) return;
  if (x < 0) { w += x; x = 0; }
  if (y < 0) { h += y; y = 0; }
  if (x + w > w_) w = w_ - x;
  if (y + h > h_) h = h_ - y;
  if (w < 1 || h < 1) return;
  uint16_t c = swapped(color);
  for (int32_t j = 0; j < h; j++) {
    uint16_t *p = buf_ + (y + j) * w_ + x;
    for (int32_t i = 0; i < w; i++) p[i] = c;
  }
}

void TFT_eSprite::drawFastHLine(int32_t x, int32_t y, int32_t w, uint32_t color) { fillRect(x, y, w, 1, color); }
void TFT_eSprite::drawFastVLine(int32_t x, int32_t y, int32_t h, uint32_t color) { fillRect(x, y, 1, h, color); }

void TFT_eSprite::drawRect(int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
  drawFastHLine(x, y, w, color);
  drawFastHLine(x, y + h - 1, w, color);
  drawFastVLine(x, y + 1, h - 2, color);
  drawFastVLine(x + w - 1, y + 1, h - 2, color);
}

void TFT_eSprite::drawLine(int32_t x0, int32_t y0, int32_t x1, int32_t y1, uint32_t color) {
  if (!buf_) return;
  bool steep = abs(y1 - y0) > abs(x1 - x0);
  if (steep) {
    std::swap(x0, y0);
    std::swap(x1, y1);
  }
  if (x0 > x1) {
    std::swap(x0, x1);
    std::swap(y0, y1);
  }
  int32_t dx = x1 - x0, dy = abs(y1 - y0);
  int32_t err = dx >> 1, ystep = -1, xs = x0, dlen = 0;
  if (y0 < y1) ystep = 1;
  for (; x0 <= x1; x0++) {
    dlen++;
    err -= dy;
    if (err < 0) {
      err += dx;
      if (steep) drawFastVLine(y0, xs, dlen, color);
      else drawFastHLine(xs, y0, dlen, color);
      dlen = 0;
      y0 += ystep;
      xs = x0 + 1;
    }
  }
  if (dlen) {
    if (steep) drawFastVLine(y0, xs, dlen, color);
    else drawFastHLine(xs, y0, dlen, color);
  }
}

void TFT_eSprite::drawCircle(int32_t x0, int32_t y0, int32_t r, uint32_t color) {
  if (r <= 0) return;
  int32_t f = 1 - r, ddF_y = -2 * r, ddF_x = 1, xs = -1, xe = 0, len = 0;
  bool first = true;
  do {
    while (f < 0) {
      ++xe;
      f += (ddF_x += 2);
    }
    f += (ddF_y += 2);
    if (xe - xs > 1) {
      if (first) {
        len = 2 * (xe - xs) - 1;
        drawFastHLine(x0 - xe, y0 + r, len, color);
        drawFastHLine(x0 - xe, y0 - r, len, color);
        drawFastVLine(x0 + r, y0 - xe, len, color);
        drawFastVLine(x0 - r, y0 - xe, len, color);
        first = false;
      } else {
        len = xe - xs++;
        drawFastHLine(x0 - xe, y0 + r, len, color);
        drawFastHLine(x0 - xe, y0 - r, len, color);
        drawFastHLine(x0 + xs, y0 - r, len, color);
        drawFastHLine(x0 + xs, y0 + r, len, color);
        drawFastVLine(x0 + r, y0 + xs, len, color);
        drawFastVLine(x0 + r, y0 - xe, len, color);
        drawFastVLine(x0 - r, y0 - xe, len, color);
        drawFastVLine(x0 - r, y0 + xs, len, color);
      }
    } else {
      ++xs;
      drawPixel(x0 - xe, y0 + r, color);
      drawPixel(x0 - xe, y0 - r, color);
      drawPixel(x0 + xs, y0 - r, color);
      drawPixel(x0 + xs, y0 + r, color);
      drawPixel(x0 + r, y0 + xs, color);
      drawPixel(x0 + r, y0 - xe, color);
      drawPixel(x0 - r, y0 - xe, color);
      drawPixel(x0 - r, y0 + xs, color);
    }
    xs = xe;
  } while (xe < --r);
}

void TFT_eSprite::fillCircle(int32_t x0, int32_t y0, int32_t r, uint32_t color) {
  int32_t x = 0, dx = 1, dy = r + r, p = -(r >> 1);
  drawFastHLine(x0 - r, y0, dy + 1, color);
  while (x < r) {
    if (p >= 0) {
      drawFastHLine(x0 - x, y0 + r, dx, color);
      drawFastHLine(x0 - x, y0 - r, dx, color);
      dy -= 2;
      p -= dy;
      r--;
    }
    dx += 2;
    p += dx;
    x++;
    drawFastHLine(x0 - r, y0 + x, dy + 1, color);
    drawFastHLine(x0 - r, y0 - x, dy + 1, color);
  }
}

void TFT_eSprite::circleHelper(int32_t x0, int32_t y0, int32_t rr, uint8_t corner, uint32_t color) {
  if (rr <= 0) return;
  int32_t f = 1 - rr, ddF_x = 1, ddF_y = -2 * rr, xe = 0, xs = 0, len = 0;
  do {
    while (f < 0) {
      ++xe;
      f += (ddF_x += 2);
    }
    f += (ddF_y += 2);
    if (xe - xs == 1) {
      if (corner & 0x1) { drawPixel(x0 - xe, y0 - rr, color); drawPixel(x0 - rr, y0 - xe, color); }
      if (corner & 0x2) { drawPixel(x0 + rr, y0 - xe, color); drawPixel(x0 + xs + 1, y0 - rr, color); }
      if (corner & 0x4) { drawPixel(x0 + xs + 1, y0 + rr, color); drawPixel(x0 + rr, y0 + xs + 1, color); }
      if (corner & 0x8) { drawPixel(x0 - rr, y0 + xs + 1, color); drawPixel(x0 - xe, y0 + rr, color); }
    } else {
      len = xe - xs++;
      if (corner & 0x1) { drawFastHLine(x0 - xe, y0 - rr, len, color); drawFastVLine(x0 - rr, y0 - xe, len, color); }
      if (corner & 0x2) { drawFastVLine(x0 + rr, y0 - xe, len, color); drawFastHLine(x0 + xs, y0 - rr, len, color); }
      if (corner & 0x4) { drawFastHLine(x0 + xs, y0 + rr, len, color); drawFastVLine(x0 + rr, y0 + xs, len, color); }
      if (corner & 0x8) { drawFastVLine(x0 - rr, y0 + xs, len, color); drawFastHLine(x0 - xe, y0 + rr, len, color); }
    }
    xs = xe;
  } while (xe < rr--);
}

void TFT_eSprite::fillCircleHelper(int32_t x0, int32_t y0, int32_t r, uint8_t corner, int32_t delta,
                                   uint32_t color) {
  int32_t f = 1 - r, ddF_x = 1, ddF_y = -r - r, y = 0;
  delta++;
  while (y < r) {
    if (f >= 0) {
      if (corner & 0x1) drawFastHLine(x0 - y, y0 + r, y + y + delta, color);
      if (corner & 0x2) drawFastHLine(x0 - y, y0 - r, y + y + delta, color);
      r--;
      ddF_y += 2;
      f += ddF_y;
    }
    y++;
    ddF_x += 2;
    f += ddF_x;
    if (corner & 0x1) drawFastHLine(x0 - r, y0 + y, r + r + delta, color);
    if (corner & 0x2) drawFastHLine(x0 - r, y0 - y, r + r + delta, color);
  }
}

void TFT_eSprite::drawRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color) {
  drawFastHLine(x + r, y, w - r - r, color);
  drawFastHLine(x + r, y + h - 1, w - r - r, color);
  drawFastVLine(x, y + r, h - r - r, color);
  drawFastVLine(x + w - 1, y + r, h - r - r, color);
  circleHelper(x + r, y + r, r, 1, color);
  circleHelper(x + w - r - 1, y + r, r, 2, color);
  circleHelper(x + w - r - 1, y + h - r - 1, r, 4, color);
  circleHelper(x + r, y + h - r - 1, r, 8, color);
}

void TFT_eSprite::fillRoundRect(int32_t x, int32_t y, int32_t w, int32_t h, int32_t r, uint32_t color) {
  fillRect(x, y + r, w, h - r - r, color);
  fillCircleHelper(x + r, y + h - r - 1, r, 1, w - r - r - 1, color);
  fillCircleHelper(x + r, y + r, r, 2, w - r - r - 1, color);
}

void TFT_eSprite::drawEllipse(int16_t x0, int16_t y0, int32_t rx, int32_t ry, uint16_t color) {
  if (rx < 2 || ry < 2) return;
  int32_t x, y, rx2 = rx * rx, ry2 = ry * ry, fx2 = 4 * rx2, fy2 = 4 * ry2, s;
  for (x = 0, y = ry, s = 2 * ry2 + rx2 * (1 - 2 * ry); ry2 * x <= rx2 * y; x++) {
    drawPixel(x0 + x, y0 + y, color);
    drawPixel(x0 - x, y0 + y, color);
    drawPixel(x0 - x, y0 - y, color);
    drawPixel(x0 + x, y0 - y, color);
    if (s >= 0) {
      s += fx2 * (1 - y);
      y--;
    }
    s += ry2 * ((4 * x) + 6);
  }
  for (x = rx, y = 0, s = 2 * rx2 + ry2 * (1 - 2 * rx); rx2 * y <= ry2 * x; y++) {
    drawPixel(x0 + x, y0 + y, color);
    drawPixel(x0 - x, y0 + y, color);
    drawPixel(x0 - x, y0 - y, color);
    drawPixel(x0 + x, y0 - y, color);
    if (s >= 0) {
      s += fy2 * (1 - x);
      x--;
    }
    s += rx2 * ((4 * y) + 6);
  }
}

void TFT_eSprite::fillEllipse(int16_t x0, int16_t y0, int32_t rx, int32_t ry, uint16_t color) {
  if (rx < 2 || ry < 2) return;
  int32_t x, y, rx2 = rx * rx, ry2 = ry * ry, fx2 = 4 * rx2, fy2 = 4 * ry2, s;
  for (x = 0, y = ry, s = 2 * ry2 + rx2 * (1 - 2 * ry); ry2 * x <= rx2 * y; x++) {
    drawFastHLine(x0 - x, y0 - y, x + x + 1, color);
    drawFastHLine(x0 - x, y0 + y, x + x + 1, color);
    if (s >= 0) {
      s += fx2 * (1 - y);
      y--;
    }
    s += ry2 * ((4 * x) + 6);
  }
  for (x = rx, y = 0, s = 2 * rx2 + ry2 * (1 - 2 * rx); rx2 * y <= ry2 * x; y++) {
    drawFastHLine(x0 - x, y0 - y, x + x + 1, color);
    drawFastHLine(x0 - x, y0 + y, x + x + 1, color);
    if (s >= 0) {
      s += fy2 * (1 - x);
      x--;
    }
    s += rx2 * ((4 * y) + 6);
  }
}

void TFT_eSprite::drawTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                               uint32_t color) {
  drawLine(x0, y0, x1, y1, color);
  drawLine(x1, y1, x2, y2, color);
  drawLine(x2, y2, x0, y0, color);
}

void TFT_eSprite::fillTriangle(int32_t x0, int32_t y0, int32_t x1, int32_t y1, int32_t x2, int32_t y2,
                               uint32_t color) {
  int32_t a, b, y, last;
  if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
  if (y1 > y2) { std::swap(y2, y1); std::swap(x2, x1); }
  if (y0 > y1) { std::swap(y0, y1); std::swap(x0, x1); }
  if (y0 == y2) {
    a = b = x0;
    if (x1 < a) a = x1;
    else if (x1 > b) b = x1;
    if (x2 < a) a = x2;
    else if (x2 > b) b = x2;
    drawFastHLine(a, y0, b - a + 1, color);
    return;
  }
  int32_t dx01 = x1 - x0, dy01 = y1 - y0, dx02 = x2 - x0, dy02 = y2 - y0, dx12 = x2 - x1, dy12 = y2 - y1, sa = 0,
          sb = 0;
  last = (y1 == y2) ? y1 : y1 - 1;
  for (y = y0; y <= last; y++) {
    a = x0 + sa / dy01;
    b = x0 + sb / dy02;
    sa += dx01;
    sb += dx02;
    if (a > b) std::swap(a, b);
    drawFastHLine(a, y, b - a + 1, color);
  }
  sa = dx12 * (y - y1);
  sb = dx02 * (y - y0);
  for (; y <= y2; y++) {
    a = x1 + sa / dy12;
    b = x0 + sb / dy02;
    sa += dx12;
    sb += dx02;
    if (a > b) std::swap(a, b);
    drawFastHLine(a, y, b - a + 1, color);
  }
}

void TFT_eSprite::pushImage(int32_t x, int32_t y, int32_t w, int32_t h, const uint16_t *data) {
  for (int32_t j = 0; j < h; j++)
    for (int32_t i = 0; i < w; i++) drawPixel(x + i, y + j, data[j * w + i]);
}

// ---------------- text ----------------

int16_t TFT_eSprite::fontHeight(uint8_t font) const {
  if (font > 8) return 0;
  return FONTS[font].height * size_;
}

int16_t TFT_eSprite::textWidth(const char *s, uint8_t font) const {
  int32_t w = 0;
  if (!s) return 0;
  if (font > 1 && font < 9) {
    const unsigned char *wt = FONTS[font].widthtbl;
    for (; *s; s++) {
      uint8_t c = (uint8_t)*s;
      w += (c > 31 && c < 128) ? wt[c - 32] : wt[0];  // anything else counts as a space
    }
  } else {
    while (*s++) w += 6;
  }
  return (int16_t)(w * size_);
}

// Font 1 into a plain RGB565 buffer: the PC version's key help under the screen.
void pcGlcdText(uint16_t *buf, int bw, int bh, int x, int y, const char *s, uint16_t fg) {
  for (; *s; s++, x += 6) {
    uint8_t c = (uint8_t)*s;
    if (c < 32 || x + 5 > bw) continue;
    for (int i = 0; i < 5; i++) {
      uint8_t line = font[c * 5 + i];
      for (int j = 0; j < 8; j++, line >>= 1)
        if ((line & 1) && y + j >= 0 && y + j < bh) buf[(y + j) * bw + x + i] = fg;
    }
  }
}

// Font 1 (GLCD, 5 x 7 in a 6 x 8 cell), as Sprite.cpp draws it.
void TFT_eSprite::glcdChar(int32_t x, int32_t y, uint8_t c) {
  if (c < 32) return;
  if (x >= w_ || y >= h_ || x + 6 * size_ - 1 < 0 || y + 8 * size_ - 1 < 0) return;
  if (c > 175) c++;  // TFT_eSPI's _cp437 is off
  bool fillbg = bg_ != fg_;
  for (int8_t i = 0; i < 6; i++) {
    uint8_t line = i == 5 ? 0 : font[c * 5 + i];
    for (int8_t j = 0; j < 8; j++, line >>= 1) {
      if (size_ == 1) {
        if (line & 1) drawPixel(x + i, y + j, fg_);
        else if (fillbg) drawPixel(x + i, y + j, bg_);
      } else {
        if (line & 1) fillRect(x + i * size_, y + j * size_, size_, size_, fg_);
        else if (fillbg) fillRect(x + i * size_, y + j * size_, size_, size_, bg_);
      }
    }
  }
}

int16_t TFT_eSprite::drawChar(uint16_t c, int32_t x, int32_t y, uint8_t font) {
  if (!c) return 0;
  if (font == 1) {
    if (c <= 255) glcdChar(x, y, (uint8_t)c);
    return 6 * size_;
  }
  if (font < 2 || font > 8 || !FONTS[font].chartbl || c < 32 || c > 127) return 0;
  c -= 32;
  const uint8_t *data = FONTS[font].chartbl[c];
  int32_t width = FONTS[font].widthtbl[c], height = FONTS[font].height;
  if (font == 2) {  // 1 bit per pixel, rows padded to whole bytes
    int32_t bytes = (width + 6) / 8, pY = y;
    for (int32_t i = 0; i < height; i++, pY += size_) {
      if (fg_ != bg_) fillRect(x, pY, width * size_, size_, bg_);
      for (int32_t k = 0; k < bytes; k++) {
        uint8_t line = data[bytes * i + k];
        for (int b = 0; b < 8 && line; b++)
          if (line & (0x80 >> b)) fillRect(x + (k * 8 + b) * size_, pY, size_, size_, fg_);
      }
    }
    return (int16_t)(width * size_);
  }
  // Fonts 4, 6, 7, 8: run-length encoded. A byte with the top bit set is a run
  // of (low 7 bits + 1) ink pixels, otherwise a run of background pixels.
  int32_t total = width * height, pc = 0;
  while (pc < total) {
    uint8_t line = *data++;
    bool ink = line & 0x80;
    int32_t run = (line & 0x7F) + 1;
    if (ink || fg_ != bg_) {
      uint16_t col = ink ? fg_ : bg_;
      for (int32_t k = 0; k < run && pc + k < total; k++) {
        int32_t px = (pc + k) % width, py = (pc + k) / width;
        fillRect(x + px * size_, y + py * size_, size_, size_, col);
      }
    }
    pc += run;
  }
  return (int16_t)(width * size_);
}

int16_t TFT_eSprite::drawString(const char *s, int32_t poX, int32_t poY, uint8_t font) {
  if (!s || font > 8) return 0;
  int16_t sumX = 0;
  uint8_t padding = 1;
  uint16_t cwidth = textWidth(s, font);
  uint16_t cheight = 8 * size_;
  uint16_t baseline = 0;
  if (font != 1) {
    baseline = FONTS[font].baseline * size_;
    cheight = fontHeight(font);
  }
  if (datum_ || padX_) {
    switch (datum_) {
      case TC_DATUM: poX -= cwidth / 2; padding += 1; break;
      case TR_DATUM: poX -= cwidth; padding += 2; break;
      case ML_DATUM: poY -= cheight / 2; break;
      case MC_DATUM: poX -= cwidth / 2; poY -= cheight / 2; padding += 1; break;
      case MR_DATUM: poX -= cwidth; poY -= cheight / 2; padding += 2; break;
      case BL_DATUM: poY -= cheight; break;
      case BC_DATUM: poX -= cwidth / 2; poY -= cheight; padding += 1; break;
      case BR_DATUM: poX -= cwidth; poY -= cheight; padding += 2; break;
      case L_BASELINE: poY -= baseline; break;
      case C_BASELINE: poX -= cwidth / 2; poY -= baseline; padding += 1; break;
      case R_BASELINE: poX -= cwidth; poY -= baseline; padding += 2; break;
    }
  }
  uint16_t len = (uint16_t)strlen(s), n = 0;
  while (n < len) {
    uint16_t c = decodeUtf8((const uint8_t *)s, n, len);
    sumX += drawChar(c, poX + sumX, poY, font);
  }
  if (padX_ > cwidth && fg_ != bg_) {
    int16_t padXc = poX + cwidth;
    switch (padding) {
      case 1: fillRect(padXc, poY, padX_ - cwidth, cheight, bg_); break;
      case 2:
        fillRect(padXc, poY, (padX_ - cwidth) >> 1, cheight, bg_);
        padXc = poX - ((padX_ - cwidth) >> 1);
        fillRect(padXc, poY, (padX_ - cwidth) >> 1, cheight, bg_);
        break;
      case 3:
        if (padXc > padX_) padXc = padX_;
        fillRect(poX + cwidth - padXc, poY, padXc - cwidth, cheight, bg_);
        break;
    }
  }
  return sumX;
}

int16_t TFT_eSprite::drawCentreString(const char *s, int32_t x, int32_t y, uint8_t font) {
  uint8_t d = datum_;
  datum_ = TC_DATUM;
  int16_t w = drawString(s, x, y, font);
  datum_ = d;
  return w;
}

int16_t TFT_eSprite::drawRightString(const char *s, int32_t x, int32_t y, uint8_t font) {
  uint8_t d = datum_;
  datum_ = TR_DATUM;
  int16_t w = drawString(s, x, y, font);
  datum_ = d;
  return w;
}
