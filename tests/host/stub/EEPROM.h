// ESP8266 and Pico W: one 4096-byte sector; commit() erases all of it and writes
// back only the size given to begin().
#pragma once
#include "Arduino.h"
extern uint8_t g_flash[4096];
class EEPROMClass {
public:
  void begin(size_t size) {
    if (_data && size != _size) { delete[] _data; _data = nullptr; }
    if (!_data) _data = new uint8_t[size];
    _size = size;
    memcpy(_data, g_flash, size);
    _dirty = false;
  }
  template <class T> T& get(int at, T& t) { if (at + sizeof(T) <= _size) memcpy((void*)&t, _data + at, sizeof(T)); return t; }
  template <class T> const T& put(int at, const T& t) {
    if (at + sizeof(T) <= _size && memcmp(_data + at, (const void*)&t, sizeof(T)) != 0) { memcpy(_data + at, (const void*)&t, sizeof(T)); _dirty = true; }
    return t;
  }
  uint8_t read(int at) { return (size_t)at < _size ? _data[at] : 0; }
  void write(int at, uint8_t v) { if ((size_t)at < _size) { _data[at] = v; _dirty = true; } }
  bool commit() {
    if (!_size || !_data) return false;
    if (_dirty) { memset(g_flash, 0xFF, sizeof g_flash); memcpy(g_flash, _data, _size); _dirty = false; }
    return true;
  }
  bool end() { bool ok = commit(); delete[] _data; _data = nullptr; _size = 0; return ok; }
private:
  uint8_t* _data = nullptr;
  size_t _size = 0;
  bool _dirty = false;
};
extern EEPROMClass EEPROM;
