// NVS kept in memory for the length of the run.
#pragma once
#include <Arduino.h>
#include <map>
#include <string>
class Preferences {
 public:
  bool begin(const char* space, bool = false) {
    space_ = std::string(space) + "/";
    return true;
  }
  void end() {}
  bool isKey(const char* key) { return store().count(space_ + key) != 0; }
  bool remove(const char* key) { return store().erase(space_ + key) != 0; }
  bool clear() { return true; }
#define SIM_PREF(Name, Type)                                                        \
  Type get##Name(const char* key, Type fallback = 0) {                              \
    auto it = store().find(space_ + key);                                           \
    return it == store().end() ? fallback : static_cast<Type>(atol(it->second.c_str())); \
  }                                                                                 \
  size_t put##Name(const char* key, Type value) {                                   \
    store()[space_ + key] = std::to_string(value);                                  \
    return sizeof(Type);                                                            \
  }
  SIM_PREF(UChar, uint8_t)
  SIM_PREF(UShort, uint16_t)
  SIM_PREF(UInt, uint32_t)
  SIM_PREF(Bool, bool)
#undef SIM_PREF
  size_t getString(const char* key, char* out, size_t size) {
    auto it = store().find(space_ + key);
    if (it == store().end() || size == 0) return 0;
    snprintf(out, size, "%s", it->second.c_str());
    return strlen(out) + 1;
  }
  String getString(const char* key, const char* fallback = "") {
    auto it = store().find(space_ + key);
    return String(it == store().end() ? fallback : it->second.c_str());
  }
  size_t getBytesLength(const char* key) {
    auto it = store().find(space_ + key);
    return it == store().end() ? 0 : it->second.size();
  }
  size_t getBytes(const char* key, void* out, size_t size) {
    auto it = store().find(space_ + key);
    if (it == store().end() || it->second.size() > size) return 0;
    memcpy(out, it->second.data(), it->second.size());
    return it->second.size();
  }
  size_t putBytes(const char* key, const void* data, size_t size) {
    store()[space_ + key].assign(static_cast<const char*>(data), size);
    return size;
  }
  size_t putString(const char* key, const char* value) {
    store()[space_ + key] = value;
    return strlen(value);
  }

 private:
  static std::map<std::string, std::string>& store() {
    static std::map<std::string, std::string> data;
    return data;
  }
  std::string space_;
};
