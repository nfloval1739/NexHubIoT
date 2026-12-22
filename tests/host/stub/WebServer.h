#pragma once
#include "World.h"
enum { HTTP_GET, HTTP_POST };
struct WebServer {
  std::map<std::string, std::function<void()>> routes;
  explicit WebServer(int) {}
  void on(const char* path, int, std::function<void()> f) { routes[path] = f; }
  void onNotFound(std::function<void()>) {}
  void begin() {}
  void stop() {}
  void handleClient() {
    if (W.openPage) { W.openPage = false; routes["/"](); }
    if (!W.form.empty()) { g_ms += 8; routes["/save"](); W.form.clear(); }  // 8 ms: writing to flash
  }
  String arg(const char* name) { return String(W.form.count(name) ? W.form[name] : std::string()); }
  void send(int status, const char*, const String& body) { W.pageStatus = status; W.page = body.s; W.pageSentAt = g_ms; }
  void sendHeader(const char*, const String&, bool = false) {}
};
