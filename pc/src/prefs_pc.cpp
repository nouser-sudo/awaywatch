// PC version: Preferences (pc/shim/Preferences.h). Every namespace is one
// file, pc\data\nvs\<namespace>.bin, rewritten whole after each change (they
// are small). All Preferences objects share one copy of each namespace, as
// they share the board's flash.
#include <Preferences.h>
#include <map>
#include <mutex>
#include <string>
#include <vector>
#include "pc.h"

namespace {
struct Entry {
  char type;
  std::vector<uint8_t> data;
};
typedef std::map<std::string, Entry> Space;
std::mutex mtx;
std::map<std::string, Space> spaces;

std::string fileFor(const std::string &ns) { return pcDataPath("nvs\\" + ns + ".bin"); }

Space &load(const std::string &ns) {
  auto it = spaces.find(ns);
  if (it != spaces.end()) return it->second;
  Space &s = spaces[ns];
  FILE *f = fopen(fileFor(ns).c_str(), "rb");
  if (!f) return s;
  for (;;) {
    uint8_t kl;
    if (fread(&kl, 1, 1, f) != 1) break;
    std::string key(kl, '\0');
    char type;
    uint32_t len;
    if (fread(&key[0], 1, kl, f) != kl || fread(&type, 1, 1, f) != 1 || fread(&len, 4, 1, f) != 1 || len > (1 << 20))
      break;
    Entry e{type, std::vector<uint8_t>(len)};
    if (len && fread(e.data.data(), 1, len, f) != len) break;
    s[key] = e;
  }
  fclose(f);
  return s;
}

void save(const std::string &ns) {
  const Space &s = spaces[ns];
  std::string path = fileFor(ns), tmp = path + ".new";
  FILE *f = fopen(tmp.c_str(), "wb");
  if (!f) return;
  for (const auto &kv : s) {
    uint8_t kl = (uint8_t)kv.first.size();
    uint32_t len = (uint32_t)kv.second.data.size();
    fwrite(&kl, 1, 1, f);
    fwrite(kv.first.data(), 1, kl, f);
    fwrite(&kv.second.type, 1, 1, f);
    fwrite(&len, 4, 1, f);
    if (len) fwrite(kv.second.data.data(), 1, len, f);
  }
  fclose(f);
  remove(path.c_str());
  rename(tmp.c_str(), path.c_str());
}
}  // namespace

bool Preferences::begin(const char *name, bool readOnly, const char *) {
  if (!name || !*name || strlen(name) > 15) return false;  // NVS namespaces are at most 15 characters
  strlcpy(ns_, name, sizeof ns_);
  readOnly_ = readOnly;
  open_ = true;
  std::lock_guard<std::mutex> l(mtx);
  load(ns_);
  return true;
}

void Preferences::end() { open_ = false; }

bool Preferences::clear() {
  if (!open_ || readOnly_) return false;
  std::lock_guard<std::mutex> l(mtx);
  load(ns_).clear();
  save(ns_);
  return true;
}

bool Preferences::remove(const char *key) {
  if (!open_ || readOnly_) return false;
  std::lock_guard<std::mutex> l(mtx);
  bool had = load(ns_).erase(key) > 0;
  if (had) save(ns_);
  return had;
}

bool Preferences::isKey(const char *key) {
  if (!open_) return false;
  std::lock_guard<std::mutex> l(mtx);
  return load(ns_).count(key) > 0;
}

size_t Preferences::putRaw(const char *k, char type, const void *v, size_t n) {
  if (!open_ || readOnly_ || !k || strlen(k) > 15) return 0;  // NVS keys are at most 15 characters
  std::lock_guard<std::mutex> l(mtx);
  Entry e{type, std::vector<uint8_t>((const uint8_t *)v, (const uint8_t *)v + n)};
  Space &s = load(ns_);
  auto it = s.find(k);
  if (it == s.end() || it->second.type != e.type || it->second.data != e.data) {
    s[k] = e;
    save(ns_);
  }
  return n ? n : (type == 's' ? 1 : 0);
}

bool Preferences::getRaw(const char *k, char type, void *out, size_t n) {
  if (!open_) return false;
  std::lock_guard<std::mutex> l(mtx);
  Space &s = load(ns_);
  auto it = s.find(k);
  if (it == s.end() || it->second.type != type || it->second.data.size() != n) return false;
  memcpy(out, it->second.data.data(), n);
  return true;
}

String Preferences::getString(const char *k, const String &d) {
  if (!open_) return d;
  std::lock_guard<std::mutex> l(mtx);
  Space &s = load(ns_);
  auto it = s.find(k);
  if (it == s.end() || it->second.type != 's') return d;
  return String(std::string(it->second.data.begin(), it->second.data.end()));
}

size_t Preferences::getBytesLength(const char *k) {
  if (!open_) return 0;
  std::lock_guard<std::mutex> l(mtx);
  Space &s = load(ns_);
  auto it = s.find(k);
  return (it == s.end() || it->second.type != 'b') ? 0 : it->second.data.size();
}

size_t Preferences::getBytes(const char *k, void *buf, size_t maxLen) {
  if (!open_) return 0;
  std::lock_guard<std::mutex> l(mtx);
  Space &s = load(ns_);
  auto it = s.find(k);
  if (it == s.end() || it->second.type != 'b' || it->second.data.size() > maxLen) return 0;
  memcpy(buf, it->second.data.data(), it->second.data.size());
  return it->second.data.size();
}
