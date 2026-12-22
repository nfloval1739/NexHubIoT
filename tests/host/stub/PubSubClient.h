#pragma once
#include "WiFiClientSecure.h"
struct PubSubClient;
extern PubSubClient* g_mqtt;
struct PubSubClient {
  bool up = false;
  int attempts = 0;
  std::string pushed;  // delivered on the next loop()
  void (*callback)(char*, uint8_t*, unsigned) = nullptr;
  PubSubClient() { g_mqtt = this; }
  template <class C> void setClient(C&) {}
  void setServer(const char*, int) {}
  void setBufferSize(int) {}
  void setKeepAlive(int) {}
  void setSocketTimeout(int) {}
  void setCallback(void (*f)(char*, uint8_t*, unsigned)) { callback = f; }
  bool connected() { return up; }
  void disconnect() { up = false; }
  int state() { return -2; }
  bool subscribe(const char*, int) { return true; }
  bool publish(const char*, const char*, bool) { return true; }
  bool connect(const char*, const char*, const char*, const char* = nullptr, int = 0, bool = false, const char* = nullptr) {
    attempts++;
    if (W.mqttPortBlocked) { g_ms += W.tcpTimeout; return false; }
    g_ms += 600;
    return up = true;
  }
  void loop() {
    if (pushed.empty()) return;
    std::string p = pushed;
    pushed.clear();
    char topic[] = "t";
    callback(topic, (uint8_t*)&p[0], p.size());
  }
};
