#ifndef NEXHUB_IOT_H
#define NEXHUB_IOT_H

#include <Arduino.h>
#include <ArduinoJson.h>
#include <functional>
#include <type_traits>
#include <time.h>

#define NEXHUB_IOT_VERSION "1.3.2"

#if defined(ESP32)
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
  #include <HTTPClient.h>
  #define NEXHUB_IOT_BOARD "esp32"
#elif defined(ESP8266)
  #include <ESP8266WiFi.h>
  #include <WiFiClientSecureBearSSL.h>
  #include <ESP8266HTTPClient.h>
  #define NEXHUB_IOT_BOARD "esp8266"
#elif defined(ARDUINO_UNOR4_WIFI)
  #include <WiFiS3.h>
  #include <WiFiSSLClient.h>
  #define NEXHUB_IOT_BOARD "uno-r4-wifi"
#elif defined(ARDUINO_ARCH_RP2040)
  #include <WiFi.h>
  #include <WiFiClientSecure.h>
  #include <HTTPClient.h>
  #define NEXHUB_IOT_BOARD "pico-w"
#else
  #error "NexHubIoT supports Tier-1 TLS-capable boards: ESP32, ESP8266, Arduino UNO R4 WiFi, and Raspberry Pi Pico W."
#endif

// ---------------------------------------------------------------------------
// Servers
// ---------------------------------------------------------------------------
#ifndef NEXHUB_IOT_DEFAULT_ENDPOINT
#define NEXHUB_IOT_DEFAULT_ENDPOINT "https://my.govalid.org/api/v1/iot/sync/"
#endif
// RoomHub (roomhub.me) speaks the same protocol: NexHubIoT hub(token, NEXHUB_IOT_ROOMHUB_ENDPOINT);
#define NEXHUB_IOT_ROOMHUB_ENDPOINT "https://roomhub.me/api/v1/iot/sync/"

// ---------------------------------------------------------------------------
// Limits (override with -D or #define before including this header)
// ---------------------------------------------------------------------------
#ifndef NEXHUB_IOT_MAX_CHANNELS
#define NEXHUB_IOT_MAX_CHANNELS 16
#endif

#ifndef NEXHUB_IOT_MAX_HANDLERS
#define NEXHUB_IOT_MAX_HANDLERS 16
#endif

// A server sends up to 20 commands per reply (PROTOCOL.md), so keep room for all of them.
#ifndef NEXHUB_IOT_MAX_ACKS
#define NEXHUB_IOT_MAX_ACKS 20
#endif

// Command ids already run, so a command that arrives twice (pushed and polled, or
// sent again because the first reply got lost) runs once.
#ifndef NEXHUB_IOT_RECENT_COMMANDS
#define NEXHUB_IOT_RECENT_COMMANDS 24
#endif

// Readings kept while the server cannot be reached (numbers and on/off values only).
#ifndef NEXHUB_IOT_HISTORY_SIZE
  #if defined(ARDUINO_UNOR4_WIFI)
    #define NEXHUB_IOT_HISTORY_SIZE 6
  #else
    #define NEXHUB_IOT_HISTORY_SIZE 24
  #endif
#endif

#if NEXHUB_IOT_MAX_CHANNELS > 32
  #error "NEXHUB_IOT_MAX_CHANNELS can be at most 32."
#endif
#if NEXHUB_IOT_HISTORY_SIZE > 255
  #error "NEXHUB_IOT_HISTORY_SIZE can be at most 255."
#endif

// ---------------------------------------------------------------------------
// Instant commands over MQTT ("push"). Built in when PubSubClient (>= 2.8) is
// available: add  #include <PubSubClient.h>  ABOVE  #include <NexHubIoT.h>  in
// the sketch (the Arduino IDE needs that line to find the library). ESP32 and
// Pico W only: an ESP8266 cannot hold two TLS connections at once.
// Define NEXHUB_IOT_DISABLE_PUSH to leave it out.
// ---------------------------------------------------------------------------
#ifndef NEXHUB_IOT_HAS_PUSH
  #if !defined(NEXHUB_IOT_DISABLE_PUSH) && (defined(ESP32) || defined(ARDUINO_ARCH_RP2040)) && defined(__has_include)
    #if __has_include(<PubSubClient.h>)
      #define NEXHUB_IOT_HAS_PUSH 1
    #endif
  #endif
#endif
#ifndef NEXHUB_IOT_HAS_PUSH
  #define NEXHUB_IOT_HAS_PUSH 0
#endif
#if NEXHUB_IOT_HAS_PUSH
  #include <PubSubClient.h>
#endif

// ---------------------------------------------------------------------------
// Setup page: a board without saved Wi-Fi (or a token) opens its own Wi-Fi
// network with a small web page to enter them, so a board can be moved to a
// new network without reflashing. ESP32, ESP8266 and Pico W.
// ---------------------------------------------------------------------------
#if (defined(ESP32) || defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)) && !defined(NEXHUB_IOT_DISABLE_SETUP)
  #define NEXHUB_IOT_HAS_SETUP 1
#else
  #define NEXHUB_IOT_HAS_SETUP 0
#endif

// Raspberry Pi Pico W / Pico 2 W: ask the radio itself about the link. The core's
// WiFi.status() keeps saying "connected" after the router has gone (the board still
// has its IP address) and while the board runs its own setup network.
#if defined(ARDUINO_ARCH_RP2040) && defined(PICO_CYW43_SUPPORTED)
  #define NEXHUB_IOT_PICO_RADIO 1
#else
  #define NEXHUB_IOT_PICO_RADIO 0
#endif

#if NEXHUB_IOT_HAS_SETUP
  #include <DNSServer.h>
  #if defined(ESP8266)
    #include <ESP8266WebServer.h>
    using NexHubIoTWebServer = ESP8266WebServer;
  #else
    #include <WebServer.h>
    using NexHubIoTWebServer = WebServer;
  #endif
#endif

class NexHubIoT {
public:
  using ToggleHandler     = std::function<void(bool)>;
  using TriggerHandler    = std::function<void()>;
  using SliderHandler     = std::function<void(float)>;
  using TextHandler       = std::function<void(const String&)>;
  using WiFiChangeHandler = std::function<void(bool)>;

  // deviceToken may be empty when the token is typed on the setup page (beginWithSetup).
  explicit NexHubIoT(const char* deviceToken = "", const char* endpoint = NEXHUB_IOT_DEFAULT_ENDPOINT);
  ~NexHubIoT();
  NexHubIoT(const NexHubIoT&) = delete;
  NexHubIoT& operator=(const NexHubIoT&) = delete;

  // Wi-Fi helper (non-blocking auto-reconnect & heartbeat LED run inside loop()).
  bool connectWiFi(const char* ssid, const char* password, uint32_t timeoutMs = 15000);
  void setWiFiReconnectInterval(uint32_t intervalMs);
  void onWiFiChange(WiFiChangeHandler handler);
  // Optional non-blocking heartbeat LED: double-blinks when Wi-Fi is connected, blinks
  // quickly while the setup page is open, OFF when disconnected (-1 disables).
  void setStatusLed(int8_t pin, bool activeHigh = true);

  // Configuration
  void setFirmwareVersion(const char* version);
  void setSyncInterval(uint32_t intervalMs);
  void setDebug(bool enabled);
  // Send Wi-Fi signal, MAC and local IP with each sync (default on). The MAC lets a
  // RoomHub kos bypass this board on its MikroTik hotspot login page.
  void setReportNetwork(bool enabled);

  // TLS. By default every connection is checked against the bundled root
  // certificates (Google Trust Services, Let's Encrypt, SSL.com), so a board
  // only talks to the real server.
  //   setCACert(pem)       trust these PEM roots instead (e.g. your own server).
  //   setInsecureTLS(true) switch the check off. Only for local testing: anyone
  //                        on the network path could then read the device token.
  void setCACert(const char* rootCAPem);
  void setInsecureTLS(bool insecure);
  // Certificate checks need the real date. The library syncs it over NTP before
  // the first connection; change the servers here if NTP is blocked.
  void setTimeServers(const char* primary, const char* secondary = nullptr);
  // After start-up, apply the switch/slider/text values last set from the server
  // once (so a pump comes back on after a power cut). Default: on.
  void setRestoreDesiredState(bool enabled);
  static const char* defaultRootCA();

  // Any number type (int, uint32_t, float, double, enum…), but not bool.
  template <typename T>
  using IfNumber = typename std::enable_if<
    (std::is_arithmetic<T>::value || std::is_enum<T>::value) && !std::is_same<T, bool>::value, int>::type;

  // Sensor setters (buffered and flushed on the next sync). A number that is not
  // finite (NAN from a failed sensor read) is sent as "no reading this time".
  // Texts are cut to 160 characters.
  template <typename T, IfNumber<T> = 0>
  void set(const char* key, T value) { _setNumber(key, static_cast<double>(value)); }
  void set(const char* key, bool value);
  void set(const char* key, const char* value);
  void set(const char* key, const String& value) { set(key, value.c_str()); }
  void set(const char* key, const __FlashStringHelper* value) { set(key, String(value)); }

  // Convenience rate-limited sensor helper for loop()
  template <typename T, IfNumber<T> = 0>
  void sendEvery(uint32_t intervalMs, const char* key, T value) { if (_stampDue(intervalMs, key)) set(key, value); }
  void sendEvery(uint32_t intervalMs, const char* key, bool value) { if (_stampDue(intervalMs, key)) set(key, value); }
  void sendEvery(uint32_t intervalMs, const char* key, const char* value) { if (_stampDue(intervalMs, key)) set(key, value); }
  void sendEvery(uint32_t intervalMs, const char* key, const String& value) { if (_stampDue(intervalMs, key)) set(key, value); }

  // Important changes (gas detected, door forced, tank empty): set the value and
  // sync straight away instead of waiting for the next interval. Up to 5 early
  // syncs 2 seconds apart, then one every 5 seconds, so an alarm that calls
  // event() on every loop() is not blocked by the server's rate limit.
  void sendNow();
  template <typename T, IfNumber<T> = 0>
  void event(const char* key, T value) { set(key, value); sendNow(); }
  void event(const char* key, bool value) { set(key, value); sendNow(); }
  void event(const char* key, const char* value) { set(key, value); sendNow(); }
  void event(const char* key, const String& value) { set(key, value); sendNow(); }

  // Offline history: while the server cannot be reached the library keeps a
  // timestamped copy of the number and on/off values every `intervalMs`
  // (default 60 s, 0 = off) and uploads it once the server is back, if the
  // server supports it. Up to NEXHUB_IOT_HISTORY_SIZE copies; the oldest go first.
  // Readings need the real date: from NTP, or (UNO R4 WiFi) from the server's
  // clock after the first successful sync.
  void setHistoryInterval(uint32_t intervalMs);
  uint8_t historyCount() const { return _historyCount; }

  // Control callbacks (invoked automatically when commands arrive from the server).
  // onToggle also accepts "ON"/"OFF", "true"/"false" and 1/0 from servers that send text.
  void onToggle(const char* key, ToggleHandler handler);
  void onTrigger(const char* key, TriggerHandler handler);
  void onSlider(const char* key, SliderHandler handler);
  void onText(const char* key, TextHandler handler);

  // Main scheduler — call frequently inside Arduino loop()
  void loop();

  // Trigger an immediate HTTPS sync round-trip. Inside a control callback it is
  // postponed until the callback has finished (the result is sent about a second
  // later anyway) and returns false.
  bool syncNow();

  // Lightweight verified TLS connection check (GET /api/v1/iot/ping/, no state mutation)
  bool ping(uint32_t* latencyMs = nullptr);

  // Instant commands over MQTT (see NEXHUB_IOT_HAS_PUSH). Used automatically when
  // the server offers it; setPushEnabled(false) keeps the board on polling only.
  void setPushEnabled(bool enabled);
  bool pushConnected();

#if NEXHUB_IOT_HAS_SETUP
  // Start Wi-Fi from saved settings, or open the setup page when there are none.
  // apPassword (8-63 characters) protects the setup network; use a different one
  // for each site. A password of the wrong length is refused (the page does not
  // open) rather than opening an unprotected network. "" opens an unprotected
  // network on purpose (not recommended). Returns true when Wi-Fi is connected;
  // otherwise keep calling loop(), which runs the page.
  bool beginWithSetup(const char* apName, const char* apPassword, uint32_t connectTimeoutMs = 20000);
  // Open the setup page now. It closes by itself after 5 minutes without use.
  void startSetup();
  bool setupActive() const { return _setupActive; }
  // Hold this button for holdMs WHILE THE BOARD IS RUNNING to open the setup page
  // (LOW when activeLow). The BOOT/FLASH button (GPIO 0) of an ESP32/ESP8266 is
  // fine, but do not hold it during power-up or reset: that starts the chip's
  // flashing mode and the sketch does not run.
  void setSetupButton(int8_t pin, bool activeLow = true, uint32_t holdMs = 3000);
  // Open the setup page by itself when Wi-Fi has been down this long (default 10 min, 0 = never).
  void setSetupFallback(uint32_t afterMs);
  // Erase the Wi-Fi and token saved by the setup page (the board goes back to
  // the token given to the constructor, if any).
  void forgetSettings();
#endif

  // Diagnostics
  bool isConnected() const;
  int32_t wifiRSSI() const;
  String macAddress() const;
  int lastHttpStatus() const { return _lastHttpStatus; }
  // Human-readable reason for the last failed sync ("" after a successful one).
  const String& lastError() const { return _lastError; }
  bool timeIsSet() const;
  uint32_t effectiveSyncIntervalMs() const { return _syncIntervalMs; }
  // "events", "history" or "push", as announced by the server on the last sync.
  bool serverSupports(const char* feature) const;

private:
  enum class ValueKind : uint8_t { NONE, NUMBER, BOOL, TEXT };
  enum class HandlerKind : uint8_t { TOGGLE, TRIGGER, SLIDER, TEXT };
  enum : uint8_t { FEATURE_EVENTS = 1, FEATURE_HISTORY = 2, FEATURE_PUSH = 4 };
  enum : uint8_t { WARN_CHANNELS = 1, WARN_HANDLERS = 2, WARN_KEY = 4 };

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

  // One offline snapshot: values of the state slots marked in `present`.
  struct HistoryEntry {
    uint32_t t = 0;          // Unix seconds
    uint32_t present = 0;    // bit i: slot i has a value
    uint32_t isBool = 0;     // bit i: slot i is on/off (value in boolBits)
    uint32_t boolBits = 0;
    float values[NEXHUB_IOT_MAX_CHANNELS];
  };

  String _token;
  String _defaultToken;  // the constructor's token, restored by forgetSettings()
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
  uint32_t _timeRequestedMs = 0;
  bool _insecureWarned = false;
  bool _reportNetwork = true;
  const char* _ntpPrimary = "pool.ntp.org";
  const char* _ntpSecondary = "time.google.com";
  String _lastError;
#if defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)
  BearSSL::X509List* _trustAnchors = nullptr;  // parsed once, shared by every TLS connection
  BearSSL::X509List* _trustAnchorList();
#endif

  uint32_t _syncIntervalMs = 5000;
  uint32_t _lastSyncMs = 0;
  uint32_t _lastWifiAttemptMs = 0;
  uint32_t _wifiDisconnectedSinceMs = 0;
  uint32_t _wifiReconnectIntervalMs = 15000;
  bool     _wifiStateKnown = false;
  bool     _wasWifiConnected = false;
  WiFiChangeHandler _wifiChangeCb;
#if NEXHUB_IOT_PICO_RADIO
  bool     _wifiScanning = false;     // looking for the saved network before a (blocking) join
  uint32_t _wifiScanStartedMs = 0;
  uint8_t  _wifiScanMisses = 0;
  uint8_t  _wifiJoinFailures = 0;
#endif
  int8_t   _statusLedPin = -1;
  bool     _statusLedActiveHigh = true;
  uint8_t  _consecutiveFailures = 0;  // capped at 255
  int      _lastHttpStatus = 0;
  uint32_t _retryAfterMs = 0;         // from the server's last error reply (HTTP 429)
  uint32_t _serverTime = 0;           // server_time from the last successful sync
  uint32_t _serverTimeAtMs = 0;       // millis() when it arrived

  // Server capabilities learnt from the last successful sync (PROTOCOL.md §2.2).
  uint8_t  _features = 0;
  uint16_t _maxBody = 4096;
  bool     _bootSyncDone = false;
  bool     _eventPending = false;
  bool     _ackSyncPending = false;
  bool     _serverReachable = false;
  bool     _dispatching = false;      // a control callback is running
  uint8_t  _eventTokens = 5;          // early syncs left before they are spaced out
  uint32_t _eventTokenMs = 0;
  uint8_t  _warned = 0;               // WARN_* messages already printed

  StateSlot   _state[NEXHUB_IOT_MAX_CHANNELS];
  uint8_t     _stateCount = 0;

  HandlerSlot _handlers[NEXHUB_IOT_MAX_HANDLERS];
  uint8_t     _handlerCount = 0;

  PendingAck  _acks[NEXHUB_IOT_MAX_ACKS];
  uint8_t     _ackCount = 0;

  String      _recentCommands[NEXHUB_IOT_RECENT_COMMANDS];
  uint8_t     _recentCommandNext = 0;

  HistoryEntry _history[NEXHUB_IOT_HISTORY_SIZE];
  uint8_t      _historyHead = 0;   // index of the oldest entry
  uint8_t      _historyCount = 0;
  uint8_t      _historyBatch = 20; // halved after HTTP 413
  uint32_t     _historyIntervalMs = 60000;
  uint32_t     _lastSnapshotMs = 0;

  bool _pushEnabled = true;
#if NEXHUB_IOT_HAS_PUSH
  #if defined(ESP32)
  WiFiClientSecure _pushTls;
  #else
  BearSSL::WiFiClientSecure _pushTls;
  #endif
  PubSubClient _mqtt;
  String   _pushHost;
  uint16_t _pushPort = 0;
  String   _pushUser;
  String   _pushTopic;
  String   _pushStatusTopic;
  uint16_t _pushKeepAlive = 60;
  bool     _pushConfigured = false;
  uint32_t _pushLastAttemptMs = 0;
  uint32_t _pushBackoffMs = 5000;
  bool     _pushUp = false;
  bool     _pushWasUp = false;        // connected at least once with this configuration
  uint32_t _pushUpSinceMs = 0;
  static NexHubIoT* _pushInstance;
  static void _pushCallback(char* topic, uint8_t* payload, unsigned int length);
  void _configurePush(JsonObjectConst mqtt);
  void _pushLoop(uint32_t now);
  void _pushDisconnect();
  void _pushStop();
  void _pushFailed(uint32_t now);
#endif

#if NEXHUB_IOT_HAS_SETUP
  struct SavedSettings {
    uint32_t magic = 0;
    char ssid[33] = {0};
    char pass[65] = {0};
    char token[97] = {0};
    uint32_t checksum = 0;
  };
  NexHubIoTWebServer* _web = nullptr;
  DNSServer* _dns = nullptr;
  bool     _setupActive = false;
  bool     _setupConfigured = false;  // beginWithSetup() was used
  // Why the page is open: REQUIRED (nothing saved yet: stays open), MANUAL (button or
  // startSetup()) or FALLBACK (saved Wi-Fi unreachable: closes when it comes back).
  enum class SetupMode : uint8_t { REQUIRED, MANUAL, FALLBACK };
  SetupMode _setupMode = SetupMode::REQUIRED;
  String   _setupError;               // shown on the page after a failed attempt to join
  String   _apName;
  String   _apPassword;
  String   _scanOptions;              // <option> list of nearby networks
  uint32_t _setupStartedMs = 0;
  uint32_t _setupActivityMs = 0;      // last time somebody used the page
  uint32_t _setupFallbackMs = 600000;
  int8_t   _setupPin = -1;
  bool     _setupPinActiveLow = true;
  uint32_t _setupHoldMs = 3000;
  uint32_t _setupPressedMs = 0;
  bool     _setupSaved = false;
  uint32_t _setupSavedAtMs = 0;
  bool     _setupPasswordWarned = false;
  bool     _loadSettings(SavedSettings& out);
  bool     _storeSettings(const SavedSettings& in);
  static uint32_t _settingsChecksum(const SavedSettings& s);
  bool     _setupButtonDown() const;
  void     _checkSetupButton(uint32_t now);
  void     _openSetup(SetupMode mode);
  void     _finishSetup();
  void     _closeSetup();
  void     _setupLoop(uint32_t now);
  void     _handleSetupPage();
  void     _handleSetupSave();
  void     _handleSetupRedirect();
#endif

  StateSlot* _findOrCreateState(const char* key);
  void _setNumber(const char* key, double value);
  bool _stampDue(uint32_t intervalMs, const char* key);
  void _addHandler(const char* key, const HandlerSlot& handler);
  void _warnOnce(uint8_t flag, const String& msg);
  void _queueAck(const String& id, bool ok, const String& error = "");
  bool _alreadyRan(const String& id) const;
  void _rememberCommand(const String& id);
  void _dispatchCommand(const String& id, const String& channel, JsonVariantConst val);
  void _dispatchCommands(JsonArrayConst cmds);
  void _applyDesiredState(JsonObjectConst desired);
  void _readServerInfo(JsonObjectConst data);
  bool _sync(const char* reason);
  bool _runSync();
  uint32_t _syncWaitMs() const;
  bool _earlySyncDue(uint32_t now, uint32_t sinceLast);
  void _useToken(const String& token);
  void _retrySoon();
  void _startWiFi();
  void _reconnectWiFi(uint32_t now, uint32_t retryEvery);
  void _noteFailure();
  void _readErrorBody(const String& body);
  uint32_t _unixTime() const;  // real Unix seconds, or 0 when the date is unknown
  void _snapshotHistory(uint32_t now);
  uint8_t _addHistory(JsonDocument& doc, size_t budget);
  void _dropHistory(uint8_t count);
  void _addNetwork(JsonDocument& doc) const;
  void _startNtp(uint32_t now);
  bool _clockReady(uint32_t now);
  bool _ensureTime();
  String _pingUrl() const;
  String _clientHeader() const;
  void _updateStatusLed(uint32_t now, bool connected);
  bool _httpRequest(const char* method, const String& url, const String& body, String& responseOut);
  bool _postJson(const String& body, String& responseOut);
  void _log(const String& msg) const;

  static bool _asBool(JsonVariantConst val);
};

#endif // NEXHUB_IOT_H
