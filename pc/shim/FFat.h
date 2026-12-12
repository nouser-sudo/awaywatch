#pragma once
// PC version: the board's FAT partition (FFat) as the folder pc\data\ffat
// (pc/src/ffat_pc.cpp). Sizes are the board's (about 1.4 MB).
#include <Arduino.h>

enum SeekMode { SeekSet = 0, SeekCur = 1, SeekEnd = 2 };

class File : public Print {
 public:
  File() {}
  explicit File(FILE *f) : f_(f) {}
  File(const File &) = delete;
  File &operator=(const File &) = delete;
  File(File &&o) noexcept : f_(o.f_) { o.f_ = nullptr; }
  File &operator=(File &&o) noexcept {
    if (this != &o) {
      close();
      f_ = o.f_;
      o.f_ = nullptr;
    }
    return *this;
  }
  ~File() { close(); }
  explicit operator bool() const { return f_ != nullptr; }
  size_t write(uint8_t c) override { return f_ ? fwrite(&c, 1, 1, f_) : 0; }
  size_t write(const uint8_t *b, size_t n) override { return f_ ? fwrite(b, 1, n, f_) : 0; }
  using Print::write;
  int read() {
    if (!f_) return -1;
    int c = fgetc(f_);
    return c == EOF ? -1 : c;
  }
  size_t read(uint8_t *b, size_t n) { return f_ ? fread(b, 1, n, f_) : 0; }
  size_t readBytes(char *b, size_t n) { return read((uint8_t *)b, n); }
  int available() {
    if (!f_) return 0;
    long at = ftell(f_);
    return (int)(size() - at);
  }
  bool seek(uint32_t pos, SeekMode mode = SeekSet) {
    return f_ && fseek(f_, (long)pos, mode == SeekSet ? SEEK_SET : mode == SeekCur ? SEEK_CUR : SEEK_END) == 0;
  }
  size_t position() { return f_ ? (size_t)ftell(f_) : 0; }
  size_t size() {
    if (!f_) return 0;
    long at = ftell(f_);
    fseek(f_, 0, SEEK_END);
    long n = ftell(f_);
    fseek(f_, at, SEEK_SET);
    return (size_t)n;
  }
  void flush() {
    if (f_) fflush(f_);
  }
  void close() {
    if (f_) fclose(f_);
    f_ = nullptr;
  }

 private:
  FILE *f_ = nullptr;
};

class FFatFS {
 public:
  bool begin(bool formatOnFail = false, const char *basePath = "/ffat", uint8_t maxOpen = 10,
             const char *label = nullptr);
  void end() {}
  bool format() { return true; }
  File open(const char *path, const char *mode = "r");
  bool exists(const char *path);
  bool remove(const char *path);
  bool rename(const char *from, const char *to);
  bool mkdir(const char *path);
  size_t totalBytes();
  size_t usedBytes();
  size_t freeBytes();
};
extern FFatFS FFat;
