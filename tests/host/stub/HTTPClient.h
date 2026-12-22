#pragma once
#include "WiFiClientSecure.h"
struct HTTPClient {
  std::string url, reply;
  template <class C> bool begin(C&, const String& u) { url = u.s; return true; }
  void setTimeout(int) {}
  void addHeader(const String&, const String&) {}
  int go(const std::string& body) { Reply r = W.request(url, body); reply = r.second; return r.first; }
  int GET() { return go(""); }
  int POST(const String& body) { return go(body.s); }
  String getString() { return String(reply); }
  void end() {}
  String errorToString(int) { return String("connection refused"); }
};
