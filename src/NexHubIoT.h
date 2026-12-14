#ifndef NEXHUB_IOT_H
#define NEXHUB_IOT_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <functional>
#include <time.h>

#define NEXHUB_IOT_VERSION "1.2.0"

#if defined(ESP32)
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
  #include <HTTPClient.h>
#elif defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <WiFiClientSecureBearSSL.h>
  #include <ESP8266HTTPClient.h>
#elif defined(ARDUINO_UNOR4_WIFI)
  #include <WiFiS3.h>
  #include <WiFiSSLClient.h>
#elif defined(ARDUINO_ARCH_RP2040)
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
  #include <HTTPClient.h>
#else
  #error "NexHubIoT supports Tier-1 TLS-capable boards: ESP32, ESP8266, Arduino UNO R4 WiFi, and Raspberry Pi Pico W."
#endif

#ifndef NEXHUB_IOT_DEFAULT_ENDPOINT
#define NEXHUB_IOT_DEFAULT_ENDPOINT "https://my.govalid.org/api/v1/iot/sync/"
#endif

#ifndef NEXHUB_IOT_MAX_CHANNELS
#define NEXHUB_IOT_MAX_CHANNELS 16
#endif

#ifndef NEXHUB_IOT_MAX_HANDLERS
#define NEXHUB_IOT_MAX_HANDLERS 16
#endif

#ifndef NEXHUB_IOT_MAX_ACKS
#define NEXHUB_IOT_MAX_ACKS 16
#endif

class NexHubIoT {
public:
  using ToggleHandler     = std::function<void(bool)>;
  using TriggerHandler    = std::function<void()>;
  using SliderHandler     = std::function<void(float)>;
  using TextHandler       = std::function<void(const String&)>;
  using WiFiChangeHandler = std::function<void(bool)>;

  explicit NexHubIoT(const char* deviceToken, const char* endpoint = NEXHUB_IOT_DEFAULT_ENDPOINT);

  // Wi-Fi helper (non-blocking auto-reconnect & heartbeat LED run inside loop()).
  bool connectWiFi(const char* ssid, const char* password, uint32_t timeoutMs = 15000);
  void setWiFiReconnectInterval(uint32_t intervalMs);
  void onWiFiChange(WiFiChangeHandler handler);
  // Optional non-blocking heartbeat LED: double-blinks when Wi-Fi is connected, OFF when disconnected (-1 disables).
  void setStatusLed(int8_t pin, bool activeHigh = true);

  // Configuration
  void setFirmwareVersion(const char* version);
  void setSyncInterval(uint32_t intervalMs);
  void setDebug(bool enabled);

  // TLS. By default every connection is checked against the bundled root
  // certificates (Google Trust Services, Let's Encrypt, SSL.com), so a board
  // only talks to the real NexHub server.
  //   setCACert(pem)       trust these PEM roots instead (e.g. your own server).
  //   setInsecureTLS(true) switch the check off. Only for local testing: anyone
  //                        on the network path could then read the device token.
  void setCACert(const char* rootCAPem);
  void setInsecureTLS(bool insecure);
  // Certificate checks need the real date. The library syncs it over NTP before
  // the first connection; change the servers here if NTP is blocked.
  void setTimeServers(const char* primary, const char* secondary = nullptr);
  // After start-up, apply the switch/slider/text values last set from NexHub
  // once (so a pump comes back on after a power cut). Default: on.
  void setRestoreDesiredState(bool enabled);
  static const char* defaultRootCA();

  // Sensor setters (buffered and flushed on the next sync)
  void set(const char* key, float value);
  void set(const char* key, double value);
  void set(const char* key, int value);
  void set(const char* key, long value);
  void set(const char* key, bool value);
  void set(const char* key, const char* value);
  void set(const char* key, const String& value);

  // Convenience rate-limited sensor helper for loop()
  void sendEvery(uint32_t intervalMs, const char* key, float value);
  void sendEvery(uint32_t intervalMs, const char* key, bool value);
  void sendEvery(uint32_t intervalMs, const char* key, const char* value);

  // Control callbacks (invoked automatically when commands arrive from NexHub)
  void onToggle(const char* key, ToggleHandler handler);
  void onTrigger(const char* key, TriggerHandler handler);
  void onSlider(const char* key, SliderHandler handler);
  void onText(const char* key, TextHandler handler);

  // Main scheduler — call frequently inside Arduino loop()
  void loop();

  // Trigger an immediate HTTPS sync round-trip
  bool syncNow();

  // Lightweight verified TLS connection check (GET /api/v1/iot/ping/, no state mutation)
  bool ping(uint32_t* latencyMs = nullptr);

  // Diagnostics
  bool isConnected() const;
  int32_t wifiRSSI() const;
  int lastHttpStatus() const { return _lastHttpStatus; }
  // Human-readable reason for the last failed sync ("" after a successful one).
  const String& lastError() const { return _lastError; }
  bool timeIsSet() const;
  uint32_t effectiveSyncIntervalMs() const { return _syncIntervalMs; }

private:
  enum class ValueKind : uint8_t { NONE, NUMBER, BOOL, TEXT };
  enum class HandlerKind : uint8_t { TOGGLE, TRIGGER, SLIDER, TEXT };

  struct StateSlot {
    String key;
    ValueKind kind = ValueKind::NONE;
    double numVal = 0.0;
    bool boolVal = false;
    String strVal;
    uint32_t lastStampedMs = 0;
  };

  struct HandlerSlot {
    String key;
    HandlerKind kind = HandlerKind::TOGGLE;
    ToggleHandler toggleCb;
    TriggerHandler triggerCb;
    SliderHandler sliderCb;
    TextHandler textCb;
  };

  struct PendingAck {
    String id;
    bool ok = true;
    String error;
  };

  String _token;
  String _endpoint;
  String _fwVersion = "1.0.0";
  String _wifiSsid;
  String _wifiPass;
  const char* _caCert = nullptr;
  bool _insecureTls = false;
  bool _debug = false;
  bool _restoreDesired = true;
  bool _desiredRestored = false;
  bool _timeRequested = false;
  bool _insecureWarned = false;
  const char* _ntpPrimary = "pool.ntp.org";
  const char* _ntpSecondary = "time.google.com";
  String _lastError;
#if defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)
  BearSSL::X509List* _trustAnchors = nullptr;  // parsed once, kept for every sync
#endif

  uint32_t _syncIntervalMs = 5000;
  uint32_t _lastSyncMs = 0;
  uint32_t _lastWifiAttemptMs = 0;
  uint32_t _wifiDisconnectedSinceMs = 0;
  uint32_t _wifiReconnectIntervalMs = 15000;
  bool     _wifiStateKnown = false;
  bool     _wasWifiConnected = false;
  WiFiChangeHandler _wifiChangeCb;
  int8_t   _statusLedPin = -1;
  bool     _statusLedActiveHigh = true;
  uint8_t  _consecutiveFailures = 0;
  int      _lastHttpStatus = 0;

  StateSlot   _state[NEXHUB_IOT_MAX_CHANNELS];
  uint8_t     _stateCount = 0;

  HandlerSlot _handlers[NEXHUB_IOT_MAX_HANDLERS];
  uint8_t     _handlerCount = 0;

  PendingAck  _acks[NEXHUB_IOT_MAX_ACKS];
  uint8_t     _ackCount = 0;

  StateSlot* _findOrCreateState(const char* key);
  void _queueAck(const String& id, bool ok, const String& error = "");
  void _dispatchCommand(const String& id, const String& channel, JsonVariantConst val);
  void _applyDesiredState(JsonObjectConst desired);
  bool _ensureTime();
  String _pingUrl() const;
  void _updateStatusLed(uint32_t now, bool connected);
  bool _httpRequest(const char* method, const String& url, const String& body, String& responseOut);
  bool _postJson(const String& body, String& responseOut);
  void _log(const String& msg) const;
};

#endif // NEXHUB_IOT_H
