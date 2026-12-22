// The simulated surroundings of the board: router, server, MQTT broker and phone.
// How each core behaves was read from its source; the notes say which one.
#pragma once
#include "Arduino.h"
#include <utility>
#include <vector>

#define WL_IDLE_STATUS 0
#define WL_CONNECTED 3
#define WL_DISCONNECTED 6

typedef std::pair<int, std::string> Reply;  // HTTP status and body

struct World {
  // Router
  std::string ssid = "Kos Wifi", pass = "rightpass1";
  bool routerUp = true, routerOpen = false, routerHidden = false;
  // Board radio
  bool link = false, ip = false, joining = false, ap = false;
  uint32_t joinedAt = 0, joinTimeout = 10000, joins = 0;
  uint32_t scanDoneAt = 0;
  // Setup page
  uint32_t apOpened = 0, apClosedAt = 0, pageSentAt = 0;
  int phones = 0;
  std::map<std::string, std::string> form;  // submitted on the next handleClient()
  bool openPage = false;                    // loaded on the next handleClient()
  std::string page;
  int pageStatus = 0;
  // Internet
  bool ntpWorks = true, mqttPortBlocked = false;
  uint32_t httpMs = 300, tcpTimeout = 30000;
  std::function<Reply(const std::string& url, const std::string& body)> server;
  std::vector<std::string> bodies;
  std::vector<uint32_t> requestAt;

  bool canJoin(const char* password) const {
    if (!routerUp) return false;
    if (!routerOpen) return password && pass == password;
#if defined(ESP32) || defined(ESP8266)
    return !password || !*password;
#else
    return !password;  // Pico W: CYW43::begin() picks WPA2 for ""; UNO R4: the module answers ERROR
#endif
  }
  void startJoin(const char* password) {
    joins++;
    link = ip = false;
    joining = canJoin(password);
    joinedAt = g_ms + 2500;
  }
  void update() {
    if (joining && routerUp && (int32_t)(g_ms - joinedAt) >= 0) { link = ip = true; joining = false; }
    if (!routerUp) link = joining = false;
#if !defined(ARDUINO_ARCH_RP2040)
    if (!link) ip = false;  // the Pico W core keeps the address (and "connected") after the router is gone
#endif
  }
  Reply request(const std::string& url, const std::string& body) {
    g_ms += httpMs;
    bodies.push_back(body);
    requestAt.push_back(g_ms);
    return server(url, body);
  }
};
extern World W;
