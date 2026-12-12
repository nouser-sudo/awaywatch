// PC version: FFat (pc/shim/FFat.h) as files in pc\data\ffat.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <FFat.h>
#include <direct.h>
#include <sys/stat.h>
#include "pc.h"

FFatFS FFat;

namespace {
constexpr size_t TOTAL = 1408 * 1024;  // the board's ffat partition, roughly

std::string pathFor(const char *p) {
  std::string rel = p ? p : "";
  while (!rel.empty() && (rel[0] == '/' || rel[0] == '\\')) rel.erase(0, 1);
  for (char &c : rel)
    if (c == '/') c = '\\';
  return pcDataPath("ffat\\" + rel);
}

size_t folderBytes(const std::string &dir) {
  size_t n = 0;
  WIN32_FIND_DATAA d;
  HANDLE h = FindFirstFileA((dir + "\\*").c_str(), &d);
  if (h == INVALID_HANDLE_VALUE) return 0;
  do {
    if (!strcmp(d.cFileName, ".") || !strcmp(d.cFileName, "..")) continue;
    if (d.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) n += folderBytes(dir + "\\" + d.cFileName);
    else n += ((size_t)d.nFileSizeHigh << 32 | d.nFileSizeLow + 4095) & ~(size_t)4095;  // whole 4 KB clusters
  } while (FindNextFileA(h, &d));
  FindClose(h);
  return n;
}
}  // namespace

bool FFatFS::begin(bool, const char *, uint8_t, const char *) {
  pcDataPath("ffat\\.");  // makes the folder
  return true;
}

File FFatFS::open(const char *path, const char *mode) {
  std::string m = mode ? mode : "r";
  if (m.find('b') == std::string::npos) m += 'b';
  FILE *f = fopen(pathFor(path).c_str(), m.c_str());
  return File(f);
}

bool FFatFS::exists(const char *path) {
  struct _stat st;
  return _stat(pathFor(path).c_str(), &st) == 0;
}
bool FFatFS::remove(const char *path) { return DeleteFileA(pathFor(path).c_str()) != 0; }
bool FFatFS::rename(const char *from, const char *to) {
  return MoveFileExA(pathFor(from).c_str(), pathFor(to).c_str(), 0) != 0;  // fails if "to" exists, as on FAT
}
bool FFatFS::mkdir(const char *path) { return _mkdir(pathFor(path).c_str()) == 0; }
size_t FFatFS::totalBytes() { return TOTAL; }
size_t FFatFS::usedBytes() { return folderBytes(pcDataDir() + "\\ffat"); }
size_t FFatFS::freeBytes() {
  size_t used = usedBytes();
  return used >= TOTAL ? 0 : TOTAL - used;
}
