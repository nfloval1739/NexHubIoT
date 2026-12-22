#pragma once
#include "World.h"
struct SecureClient {
  void setInsecure() {}
  void setCACert(const char*) {}
  void setTimeout(uint32_t ms) { W.tcpTimeout = ms; }
  void setConnectionTimeout(uint32_t ms) { W.tcpTimeout = ms; }
  void setHandshakeTimeout(unsigned long) {}
  void stop() {}
  int lastError(char*, size_t) { return 0; }
  int getLastSSLError(char*, size_t) { return 0; }
};
namespace BearSSL {
struct X509List { X509List(const char*) {} };
struct WiFiClientSecure : SecureClient { void setTrustAnchors(X509List*) {} };
}
struct WiFiClientSecure : SecureClient {};
struct NTPT { void begin(const char*, const char*) { if (W.ntpWorks) g_time = 1800000000; } };
extern NTPT NTP;
inline void configTime(long, int, const char*, const char*) { if (W.ntpWorks) g_time = 1800000000; }
