#pragma once
#include "World.h"
#define WIFI_STA 1
#define WIFI_AP 2
#define WIFI_AP_STA 3

struct WiFiT {
  int status() {
    W.update();
#if defined(ARDUINO_ARCH_RP2040)
    if (W.ap) return WL_CONNECTED;  // WiFiClass::status() in AP mode
#endif
    return W.ip ? WL_CONNECTED : WL_DISCONNECTED;
  }
  void mode(int) {}
  void setAutoReconnect(bool) {}
  void persistent(bool) {}
  void setTimeout(unsigned long ms) { W.joinTimeout = ms; }
  bool disconnect(bool = false) { W.link = W.ip = W.joining = false; return true; }
  int begin(const char*, const char* password = nullptr) {
    W.startJoin(password);
#if defined(ARDUINO_ARCH_RP2040) || defined(ARDUINO_UNOR4_WIFI)
    // CYW43::begin() and CWifi::begin() wait for the result.
    uint32_t start = g_ms;
    while (g_ms - start < W.joinTimeout && !W.link) { g_ms += 50; W.update(); }
#endif
    return status();
  }
  int RSSI() { return -55; }
  int RSSI(int i) { return -50 - i; }
  IPAddress localIP() { return {}; }
  void macAddress(uint8_t* m) { for (int i = 0; i < 6; i++) m[i] = i * 2; }
  bool seen() const { return W.routerUp && !W.routerHidden; }
  int scanNetworks(bool async = false) {
    W.scanDoneAt = g_ms + 2500;
    if (async) return -1;
    g_ms += 2500;
    return scanComplete();
  }
  int scanComplete() { return (int32_t)(g_ms - W.scanDoneAt) < 0 ? -1 : (seen() ? 2 : 1); }
  void scanDelete() {}
  const char* SSID(int i) { return i == 0 ? "Neighbour" : (seen() ? W.ssid.c_str() : nullptr); }
  IPAddress softAPIP() { return {}; }
  bool softAP(const char*, const char* = nullptr) { W.ap = true; W.apOpened++; return true; }
  bool softAPdisconnect(bool) { if (W.ap) W.apClosedAt = g_ms; W.ap = false; return true; }
  int softAPgetStationNum() { return W.phones; }
};
extern WiFiT WiFi;
