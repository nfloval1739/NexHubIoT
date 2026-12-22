// Just enough of the Arduino API to run the library on a computer, with a fake clock.
#pragma once
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <string>
#include <time.h>

extern uint32_t g_ms;     // millis()
extern long long g_time;  // the board's clock in Unix seconds, -1 while it is not set
inline uint32_t millis() { return g_ms; }
inline uint32_t micros() { return g_ms * 1000; }
inline void delay(uint32_t d) { g_ms += d; }
inline long long fakeTime() { return g_time; }
#define time(x) fakeTime()

#define PROGMEM
#define HEX 16
#define LOW 0
#define HIGH 1
#define INPUT 0
#define OUTPUT 1
#define INPUT_PULLUP 2
typedef bool boolean;
typedef unsigned char byte;
extern std::map<int, int> g_pins;  // what a button is doing; HIGH unless set
inline void pinMode(int, int) {}
inline void digitalWrite(int, int) {}
inline int digitalRead(int pin) { return g_pins.count(pin) ? g_pins[pin] : HIGH; }
inline int analogRead(int) { return 1234; }
inline uint32_t esp_random() { return 7; }

class __FlashStringHelper;
#define F(text) (reinterpret_cast<const __FlashStringHelper*>(text))

class String {
public:
  std::string s;
  String() {}
  String(const char* c) : s(c ? c : "") {}
  String(const std::string& c) : s(c) {}
  explicit String(const __FlashStringHelper* c) : s(reinterpret_cast<const char*>(c)) {}
  explicit String(char c) : s(1, c) {}
  explicit String(int v) : s(std::to_string(v)) {}
  explicit String(unsigned v) : s(std::to_string(v)) {}
  explicit String(long v) : s(std::to_string(v)) {}
  explicit String(unsigned long v) : s(std::to_string(v)) {}
  explicit String(unsigned char v) : s(std::to_string(v)) {}
  explicit String(double v, int = 2) : s(std::to_string(v)) {}
  explicit String(float v, int = 2) : s(std::to_string(v)) {}
  String(unsigned v, int base) { char t[32]; snprintf(t, sizeof t, base == 16 ? "%x" : "%u", v); s = t; }
  String& operator=(const char* c) { s = c ? c : ""; return *this; }
  const char* c_str() const { return s.c_str(); }
  unsigned length() const { return s.size(); }
  void reserve(unsigned) {}
  bool concat(const char* c) { s += c; return true; }
  bool concat(const char* c, unsigned n) { s.append(c, n); return true; }
  bool concat(char c) { s += c; return true; }
  String& operator+=(const String& o) { s += o.s; return *this; }
  String& operator+=(const char* c) { s += c; return *this; }
  String& operator+=(char c) { s += c; return *this; }
  bool operator==(const String& o) const { return s == o.s; }
  bool operator==(const char* c) const { return s == c; }
  bool operator!=(const String& o) const { return s != o.s; }
  char operator[](unsigned i) const { return s[i]; }
  bool startsWith(const String& o) const { return s.rfind(o.s, 0) == 0; }
  bool endsWith(const String& o) const { return s.size() >= o.s.size() && s.compare(s.size() - o.s.size(), o.s.size(), o.s) == 0; }
  int indexOf(char c, int f = 0) const { auto p = s.find(c, f); return p == std::string::npos ? -1 : (int)p; }
  int indexOf(const char* c, int f = 0) const { auto p = s.find(c, f); return p == std::string::npos ? -1 : (int)p; }
  String substring(int a) const { return a > (int)s.size() ? String() : String(s.substr(a)); }
  String substring(int a, int b) const { return a > (int)s.size() ? String() : String(s.substr(a, b - a)); }
  void remove(unsigned a, unsigned n) { s.erase(a, n); }
  long toInt() const { return atol(s.c_str()); }
  float toFloat() const { return atof(s.c_str()); }
  void toLowerCase() { for (auto& c : s) c = tolower(c); }
  void toUpperCase() { for (auto& c : s) c = toupper(c); }
  void trim() {
    size_t a = s.find_first_not_of(" \r\n\t");
    if (a == std::string::npos) { s = ""; return; }
    s = s.substr(a, s.find_last_not_of(" \r\n\t") - a + 1);
  }
};
class StringSumHelper : public String {};
inline String operator+(const String& a, const String& b) { return String(a.s + b.s); }
inline String operator+(const String& a, const char* b) { return String(a.s + b); }
inline String operator+(const char* a, const String& b) { return String(a + b.s); }

struct SerialT {
  std::string out;
  void print(const String& t) { out += t.s; }
  void println(const String& t) { out += t.s + "\n"; }
};
extern SerialT Serial;

struct IPAddress {
  int operator[](int) const { return 10; }
  String toString() const { return String("192.168.4.1"); }
};
