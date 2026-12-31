// Host stand-ins for the parts of the Arduino core the interface uses.
#pragma once
#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <string>
#include <strings.h>

#include <freertos/FreeRTOS.h>

// Names that the real header takes away from everyone.
typedef unsigned int word;
#define word(...) makeWord(__VA_ARGS__)
#define B0 0
#define B1 1
#define bit(b) (1UL << (b))
#define sq(x) ((x) * (x))
#define lowByte(w) ((uint8_t)((w) & 0xff))
#define highByte(w) ((uint8_t)((w) >> 8))
#define _BV(b) (1UL << (b))

using std::max;
using std::min;
#define constrain(v, lo, hi) ((v) < (lo) ? (lo) : ((v) > (hi) ? (hi) : (v)))
#define IRAM_ATTR
#define HIGH 1
#define LOW 0
#define OUTPUT 3
#define INPUT_PULLUP 5
#define F(x) x
#define PI 3.1415926535897932384626433832795

uint32_t millis();
uint32_t micros();
void delay(uint32_t ms);
inline void yield() {}
inline void delayMicroseconds(uint32_t) {}
inline void digitalWrite(int, int) {}
inline void pinMode(int, int) {}
inline bool psramFound() { return true; }
inline uint32_t getCpuFrequencyMhz() { return 240; }
inline bool setCpuFrequencyMhz(uint32_t) { return true; }
inline long random(long n) { return n > 0 ? rand() % n : 0; }

class String {
 public:
  String(const char* text = "") : s_(text != nullptr ? text : "") {}
  explicit String(char c) : s_(1, c) {}
  explicit String(int v) : s_(std::to_string(v)) {}
  const char* c_str() const { return s_.c_str(); }
  unsigned int length() const { return static_cast<unsigned int>(s_.size()); }
  bool isEmpty() const { return s_.empty(); }
  char charAt(unsigned int i) const { return i < s_.size() ? s_[i] : '\0'; }
  char operator[](unsigned int i) const { return charAt(i); }
  char& operator[](unsigned int i) { return s_[i]; }
  void reserve(unsigned int n) { s_.reserve(n); }
  bool concat(const char* text) { return concat(text, static_cast<unsigned int>(strlen(text))); }
  bool concat(const char* text, unsigned int n) {
    s_.append(text, n);
    return true;
  }
  String& operator+=(const char* text) {
    s_ += text;
    return *this;
  }
  String& operator+=(const String& other) {
    s_ += other.s_;
    return *this;
  }
  String& operator+=(char c) {
    s_ += c;
    return *this;
  }
  friend String operator+(const String& a, const String& b) { return String((a.s_ + b.s_).c_str()); }
  bool operator==(const char* text) const { return s_ == text; }
  bool operator==(const String& other) const { return s_ == other.s_; }
  bool operator!=(const char* text) const { return s_ != text; }
  int indexOf(char c, unsigned int from = 0) const { return at(s_.find(c, from)); }
  int indexOf(const char* text) const { return at(s_.find(text)); }
  int lastIndexOf(char c) const { return at(s_.rfind(c)); }
  bool startsWith(const char* text) const { return s_.compare(0, strlen(text), text) == 0; }
  bool endsWith(const char* text) const {
    const size_t n = strlen(text);
    return s_.size() >= n && s_.compare(s_.size() - n, n, text) == 0;
  }
  bool equalsIgnoreCase(const char* text) const { return strcasecmp(s_.c_str(), text) == 0; }
  String substring(unsigned int from) const { return substring(from, length()); }
  String substring(unsigned int from, unsigned int to) const {
    return from < to && from < s_.size() ? String(s_.substr(from, to - from).c_str()) : String();
  }
  void remove(unsigned int index) { remove(index, length()); }
  void remove(unsigned int index, unsigned int count) {
    if (index < s_.size()) s_.erase(index, count);
  }
  void setCharAt(unsigned int i, char c) {
    if (i < s_.size()) s_[i] = c;
  }
  void replace(const char* from, const char* to) {
    const size_t n = strlen(from);
    for (size_t i = s_.find(from); n > 0 && i != std::string::npos; i = s_.find(from, i + strlen(to))) s_.replace(i, n, to);
  }
  void trim() {
    const size_t a = s_.find_first_not_of(" \t\r\n");
    const size_t b = s_.find_last_not_of(" \t\r\n");
    s_ = a == std::string::npos ? std::string() : s_.substr(a, b - a + 1);
  }
  void toLowerCase() {
    for (char& c : s_) c = static_cast<char>(tolower(static_cast<unsigned char>(c)));
  }
  long toInt() const { return atol(s_.c_str()); }

 private:
  static int at(size_t position) { return position == std::string::npos ? -1 : static_cast<int>(position); }
  std::string s_;
};

// Only so that ArduinoJson finds the names (tests/host/providers.sh).
class Print {
 public:
  virtual ~Print() = default;
  virtual size_t write(uint8_t) = 0;
  virtual size_t write(const uint8_t* data, size_t size) {
    size_t n = 0;
    while (n < size && write(data[n]) == 1) ++n;
    return n;
  }
};
class Printable {
 public:
  virtual ~Printable() = default;
  virtual size_t printTo(Print& out) const = 0;
};

class Stream {
 public:
  virtual ~Stream() = default;
  virtual int available() = 0;
  virtual int read() = 0;
  virtual int peek() = 0;
  size_t readBytes(char* out, size_t size) {
    size_t n = 0;
    for (int c; n < size && (c = read()) >= 0;) out[n++] = static_cast<char>(c);
    return n;
  }
  virtual size_t write(uint8_t) = 0;
  virtual void flush() {}
};

inline void configTzTime(const char*, const char*, const char* = nullptr, const char* = nullptr) {}

struct SerialStub {
  void printf(const char*, ...) __attribute__((format(printf, 2, 3))) {}
  void println(const char* = "") {}
  void print(const char*) {}
};
extern SerialStub Serial;

struct EspStub {
  const char* getChipModel() { return "ESP32-S3"; }
  int getChipRevision() { return 2; }
  uint32_t getFlashChipSize() { return 16u << 20; }
  uint32_t getSketchSize() { return 2140000; }
  uint32_t getFreeSketchSpace() { return 6400000; }
  uint32_t getHeapSize() { return 320000; }
  uint32_t getMinFreeHeap() { return 141000; }
  uint32_t getFreeHeap() { return 172000; }
  uint32_t getPsramSize() { return 8u << 20; }
  uint32_t getFreePsram() { return 7000000; }
  [[noreturn]] void restart() { exit(0); }
};
extern EspStub ESP;
