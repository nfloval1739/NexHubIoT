#pragma once
#include "World.h"
extern bool g_closeFast;  // the server closes at once, with the reply still in the buffer
extern std::string g_host;
extern int g_port;
struct WiFiSSLClient {
  std::string out, in;
  size_t pos = 0;
  bool sent = false;
  void setCACert(const char*) {}
  int connect(const char* host, int port) { g_host = host; g_port = port; return W.link; }
  void print(const String& t) { out += t.s; }
  void answer() {
    if (sent) return;
    sent = true;
    size_t gap = out.find("\r\n\r\n"), path = out.find(' ') + 1;
    Reply r = W.request("https://" + g_host + out.substr(path, out.find(' ', path) - path), out.substr(gap + 4));
    if (r.first > 0) in = "HTTP/1.0 " + std::to_string(r.first) + " X\r\nContent-Type: application/json\r\n\r\n" + r.second;
  }
  int available() { answer(); return in.size() - pos; }
  bool connected() { return !g_closeFast && available() > 0; }
  int read() { return in[pos++]; }
  String readStringUntil(char end) {
    std::string line;
    while (pos < in.size()) { char c = in[pos++]; if (c == end) break; line += c; }
    return String(line);
  }
  void stop() {}
};
