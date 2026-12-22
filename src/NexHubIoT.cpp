#include "NexHubIoT.h"
#include "NexHubIoTCerts.h"

#if defined(ESP8266) && !defined(NEXHUB_IOT_FULL_CA_BUNDLE)
  #define NEXHUB_IOT_ROOT_CA NEXHUB_IOT_ROOT_CA_LIGHT
#else
  #define NEXHUB_IOT_ROOT_CA NEXHUB_IOT_ROOT_CA_FULL
#endif

// Any date after 2023-11-14 means the clock was set (boards boot in 1970 or 2021).
static const time_t NEXHUB_IOT_MIN_VALID_TIME = 1700000000;

// Earliest gap between an early sync and the previous one.
static const uint32_t NEXHUB_IOT_EVENT_GAP_MS = 2000;
static const uint32_t NEXHUB_IOT_FOLLOW_UP_GAP_MS = 1000;

NexHubIoT::NexHubIoT(const char* deviceToken, const char* endpoint)
    : _token(deviceToken ? deviceToken : ""),
      _defaultToken(deviceToken ? deviceToken : ""),
      _endpoint(endpoint && endpoint[0] ? endpoint : NEXHUB_IOT_DEFAULT_ENDPOINT) {
#if NEXHUB_IOT_HAS_PUSH
  _mqtt.setClient(_pushTls);
#endif
}

NexHubIoT::~NexHubIoT() {
#if NEXHUB_IOT_HAS_PUSH
  _pushStop();
#endif
#if NEXHUB_IOT_HAS_SETUP
  if (_setupActive) _closeSetup();
#endif
#if defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)
  delete _trustAnchors;
#endif
}

bool NexHubIoT::connectWiFi(const char* ssid, const char* password, uint32_t timeoutMs) {
  _wifiSsid = ssid ? ssid : "";
  _wifiPass = password ? password : "";
  if (_wifiSsid.length() == 0) return false;

  _log("Connecting to Wi-Fi: " + _wifiSsid);
#if defined(ESP32)
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
#elif defined(ESP8266)
  WiFi.persistent(false);
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
#endif
  WiFi.begin(_wifiSsid.c_str(), _wifiPass.c_str());

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    _updateStatusLed(millis(), false);
    delay(200);
  }
  bool ok = (WiFi.status() == WL_CONNECTED);
  _wifiStateKnown = true;
  _wasWifiConnected = ok;
  _wifiDisconnectedSinceMs = ok ? 0 : millis();
  _updateStatusLed(millis(), ok);
  if (ok) {
    IPAddress ip = WiFi.localIP();
    _log(
      "Wi-Fi connected, IP: " + String(ip[0]) + "." + String(ip[1]) + "." +
      String(ip[2]) + "." + String(ip[3]) + ", RSSI: " + String(wifiRSSI()) + " dBm"
    );
  } else {
    _log("Wi-Fi connection timed out");
  }
  if (_wifiChangeCb) _wifiChangeCb(ok);
  return ok;
}

void NexHubIoT::setWiFiReconnectInterval(uint32_t intervalMs) {
  _wifiReconnectIntervalMs = intervalMs < 5000 ? 5000 : intervalMs;
}

void NexHubIoT::onWiFiChange(WiFiChangeHandler handler) {
  _wifiChangeCb = handler;
}

void NexHubIoT::setStatusLed(int8_t pin, bool activeHigh) {
  _statusLedPin = pin;
  _statusLedActiveHigh = activeHigh;
  if (_statusLedPin >= 0) {
    pinMode(_statusLedPin, OUTPUT);
    digitalWrite(_statusLedPin, _statusLedActiveHigh ? LOW : HIGH);
  }
}

void NexHubIoT::setFirmwareVersion(const char* version) {
  if (version) _fwVersion = version;
}

void NexHubIoT::setSyncInterval(uint32_t intervalMs) {
  _syncIntervalMs = intervalMs < 1000 ? 1000 : intervalMs;
}

void NexHubIoT::setReportNetwork(bool enabled) {
  _reportNetwork = enabled;
}

void NexHubIoT::setCACert(const char* rootCAPem) {
  _caCert = rootCAPem;
#if defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)
  delete _trustAnchors;  // re-parsed with the new roots on the next connection
  _trustAnchors = nullptr;
#endif
}

#if defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)
BearSSL::X509List* NexHubIoT::_trustAnchorList() {
  if (!_trustAnchors) _trustAnchors = new BearSSL::X509List(_caCert ? _caCert : NEXHUB_IOT_ROOT_CA);
  return _trustAnchors;
}
#endif

void NexHubIoT::setInsecureTLS(bool insecure) {
  _insecureTls = insecure;
  _insecureWarned = false;
}

void NexHubIoT::setTimeServers(const char* primary, const char* secondary) {
  if (primary && primary[0]) _ntpPrimary = primary;
  _ntpSecondary = (secondary && secondary[0]) ? secondary : nullptr;
  _timeRequested = false;
}

void NexHubIoT::setRestoreDesiredState(bool enabled) {
  _restoreDesired = enabled;
}

const char* NexHubIoT::defaultRootCA() {
  return NEXHUB_IOT_ROOT_CA;
}

bool NexHubIoT::timeIsSet() const {
  return time(nullptr) > NEXHUB_IOT_MIN_VALID_TIME;
}

// The board's clock when it is set (NTP); otherwise the server's clock from the
// last successful sync plus the time since. The UNO R4 WiFi never sets its own
// clock, so this is how it timestamps offline history.
uint32_t NexHubIoT::_unixTime() const {
  time_t now = time(nullptr);
  if (now > NEXHUB_IOT_MIN_VALID_TIME) return static_cast<uint32_t>(now);
  if (_serverTime > static_cast<uint32_t>(NEXHUB_IOT_MIN_VALID_TIME)) {
    return _serverTime + (millis() - _serverTimeAtMs) / 1000UL;
  }
  return 0;
}

void NexHubIoT::_noteFailure() {
  if (_consecutiveFailures < 255) _consecutiveFailures++;  // never wraps back to 0
}

// Error replies (PROTOCOL.md §2.4) carry a readable message and, for HTTP 429,
// how long to wait.
void NexHubIoT::_readErrorBody(const String& body) {
  _retryAfterMs = 0;
  if (body.length() == 0 || body.length() > 2048) return;
  JsonDocument doc;
  if (deserializeJson(doc, body)) return;
  const char* msg = doc["error"] | "";
  if (msg[0]) {
    String text = msg;
    if (text.length() > 120) text = text.substring(0, 120);
    _lastError = "HTTP " + String(_lastHttpStatus) + ": " + text;
  }
  uint32_t retry = doc["retry_after_ms"] | 0UL;
  if (retry > 3600000UL) retry = 3600000UL;
  _retryAfterMs = retry;
}

// Certificates are only valid between two dates, so TLS needs the real time.
// Starts NTP once, then waits up to 10 s; later syncs retry if it is still unset.
bool NexHubIoT::_ensureTime() {
  if (timeIsSet()) return true;
#if defined(ARDUINO_UNOR4_WIFI)
  return true;  // the Wi-Fi module keeps its own clock and certificate store
#else
  if (!_timeRequested) {
    _timeRequested = true;
    _log(String("Setting the clock from ") + _ntpPrimary);
  #if defined(ARDUINO_ARCH_RP2040)
    NTP.begin(_ntpPrimary, _ntpSecondary ? _ntpSecondary : _ntpPrimary);
  #else
    configTime(0, 0, _ntpPrimary, _ntpSecondary);
  #endif
  }
  uint32_t start = millis();
  while (!timeIsSet() && (millis() - start) < 10000) {
    delay(100);
  }
  if (!timeIsSet()) {
    _lastError = "Waiting for network time (NTP). Certificates cannot be checked without the date.";
    _log(_lastError);
    _timeRequested = false;  // ask again next time
    return false;
  }
  _log("Clock set");
  return true;
#endif
}

void NexHubIoT::setDebug(bool enabled) {
  _debug = enabled;
}

bool NexHubIoT::isConnected() const {
  return WiFi.status() == WL_CONNECTED;
}

int32_t NexHubIoT::wifiRSSI() const {
  return isConnected() ? static_cast<int32_t>(WiFi.RSSI()) : 0;
}

String NexHubIoT::macAddress() const {
#if defined(ARDUINO_UNOR4_WIFI)
  return String("");  // the UNO R4 Wi-Fi module's byte order is not documented; never report a wrong MAC
#else
  uint8_t mac[6] = {0};
  WiFi.macAddress(mac);
  char buf[18];
  snprintf(buf, sizeof(buf), "%02X:%02X:%02X:%02X:%02X:%02X", mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
  return String(buf);
#endif
}

bool NexHubIoT::serverSupports(const char* feature) const {
  if (!feature) return false;
  if (strcmp(feature, "events") == 0) return _features & FEATURE_EVENTS;
  if (strcmp(feature, "history") == 0) return _features & FEATURE_HISTORY;
  if (strcmp(feature, "push") == 0) return _features & FEATURE_PUSH;
  return false;
}

void NexHubIoT::_updateStatusLed(uint32_t now, bool connected) {
  if (_statusLedPin < 0) return;
  uint32_t phase = now % 1200;
  bool pulse = connected && (phase < 100 || (phase >= 200 && phase < 300));
  digitalWrite(_statusLedPin, (pulse == _statusLedActiveHigh) ? HIGH : LOW);
}

NexHubIoT::StateSlot* NexHubIoT::_findOrCreateState(const char* key) {
  if (!key || !key[0]) return nullptr;
  for (uint8_t i = 0; i < _stateCount; i++) {
    if (_state[i].key == key) return &_state[i];
  }
  if (_stateCount >= NEXHUB_IOT_MAX_CHANNELS) return nullptr;
  StateSlot* slot = &_state[_stateCount++];
  slot->key = key;
  return slot;
}

void NexHubIoT::set(const char* key, float value) {
  StateSlot* s = _findOrCreateState(key);
  if (!s) return;
  s->kind = ValueKind::NUMBER;
  s->numVal = static_cast<double>(value);
}

void NexHubIoT::set(const char* key, double value) {
  StateSlot* s = _findOrCreateState(key);
  if (!s) return;
  s->kind = ValueKind::NUMBER;
  s->numVal = value;
}

void NexHubIoT::set(const char* key, int value) {
  set(key, static_cast<double>(value));
}

void NexHubIoT::set(const char* key, long value) {
  set(key, static_cast<double>(value));
}

void NexHubIoT::set(const char* key, bool value) {
  StateSlot* s = _findOrCreateState(key);
  if (!s) return;
  s->kind = ValueKind::BOOL;
  s->boolVal = value;
}

void NexHubIoT::set(const char* key, const char* value) {
  StateSlot* s = _findOrCreateState(key);
  if (!s) return;
  s->kind = ValueKind::TEXT;
  s->strVal = value ? value : "";
}

void NexHubIoT::set(const char* key, const String& value) {
  set(key, value.c_str());
}

void NexHubIoT::sendEvery(uint32_t intervalMs, const char* key, float value) {
  StateSlot* s = _findOrCreateState(key);
  if (!s) return;
  uint32_t now = millis();
  if (s->lastStampedMs == 0 || (now - s->lastStampedMs) >= intervalMs) {
    s->lastStampedMs = now;
    s->kind = ValueKind::NUMBER;
    s->numVal = static_cast<double>(value);
  }
}

void NexHubIoT::sendEvery(uint32_t intervalMs, const char* key, bool value) {
  StateSlot* s = _findOrCreateState(key);
  if (!s) return;
  uint32_t now = millis();
  if (s->lastStampedMs == 0 || (now - s->lastStampedMs) >= intervalMs) {
    s->lastStampedMs = now;
    s->kind = ValueKind::BOOL;
    s->boolVal = value;
  }
}

void NexHubIoT::sendEvery(uint32_t intervalMs, const char* key, const char* value) {
  StateSlot* s = _findOrCreateState(key);
  if (!s) return;
  uint32_t now = millis();
  if (s->lastStampedMs == 0 || (now - s->lastStampedMs) >= intervalMs) {
    s->lastStampedMs = now;
    s->kind = ValueKind::TEXT;
    s->strVal = value ? value : "";
  }
}

void NexHubIoT::sendNow() {
  _eventPending = true;
}

void NexHubIoT::event(const char* key, float value) {
  set(key, value);
  sendNow();
}

void NexHubIoT::event(const char* key, bool value) {
  set(key, value);
  sendNow();
}

void NexHubIoT::event(const char* key, const char* value) {
  set(key, value);
  sendNow();
}

void NexHubIoT::onToggle(const char* key, ToggleHandler handler) {
  if (!key || _handlerCount >= NEXHUB_IOT_MAX_HANDLERS) return;
  HandlerSlot& slot = _handlers[_handlerCount++];
  slot.key = key;
  slot.kind = HandlerKind::TOGGLE;
  slot.toggleCb = handler;
}

void NexHubIoT::onTrigger(const char* key, TriggerHandler handler) {
  if (!key || _handlerCount >= NEXHUB_IOT_MAX_HANDLERS) return;
  HandlerSlot& slot = _handlers[_handlerCount++];
  slot.key = key;
  slot.kind = HandlerKind::TRIGGER;
  slot.triggerCb = handler;
}

void NexHubIoT::onSlider(const char* key, SliderHandler handler) {
  if (!key || _handlerCount >= NEXHUB_IOT_MAX_HANDLERS) return;
  HandlerSlot& slot = _handlers[_handlerCount++];
  slot.key = key;
  slot.kind = HandlerKind::SLIDER;
  slot.sliderCb = handler;
}

void NexHubIoT::onText(const char* key, TextHandler handler) {
  if (!key || _handlerCount >= NEXHUB_IOT_MAX_HANDLERS) return;
  HandlerSlot& slot = _handlers[_handlerCount++];
  slot.key = key;
  slot.kind = HandlerKind::TEXT;
  slot.textCb = handler;
}

void NexHubIoT::_queueAck(const String& id, bool ok, const String& error) {
  if (id.length() == 0) return;
  for (uint8_t i = 0; i < _ackCount; i++) {
    if (_acks[i].id == id) return;  // already waiting to be sent
  }
  if (_ackCount >= NEXHUB_IOT_MAX_ACKS) return;
  _acks[_ackCount].id = id;
  _acks[_ackCount].ok = ok;
  _acks[_ackCount].error = error;
  _ackCount++;
}

bool NexHubIoT::_alreadyRan(const String& id) const {
  for (uint8_t i = 0; i < NEXHUB_IOT_RECENT_COMMANDS; i++) {
    if (_recentCommands[i].length() > 0 && _recentCommands[i] == id) return true;
  }
  return false;
}

void NexHubIoT::_rememberCommand(const String& id) {
  _recentCommands[_recentCommandNext] = id;
  _recentCommandNext = (_recentCommandNext + 1) % NEXHUB_IOT_RECENT_COMMANDS;
}

bool NexHubIoT::_asBool(JsonVariantConst val) {
  if (val.is<bool>()) return val.as<bool>();
  if (val.is<const char*>()) {
    String s = val.as<const char*>();
    s.trim();
    s.toLowerCase();
    return s == "on" || s == "true" || s == "1" || s == "yes";
  }
  if (val.is<float>()) return val.as<float>() != 0.0f;
  return false;
}

// Runs one command at most once (PROTOCOL.md §2.3) and queues its acknowledgement.
void NexHubIoT::_dispatchCommand(const String& id, const String& channel, JsonVariantConst val) {
  if (id.length() > 0 && _alreadyRan(id)) {
    _queueAck(id, true);
    return;
  }
  bool handled = false;
  for (uint8_t i = 0; i < _handlerCount; i++) {
    if (_handlers[i].key != channel) continue;
    handled = true;
    switch (_handlers[i].kind) {
      case HandlerKind::TOGGLE:
        if (_handlers[i].toggleCb) {
          bool on = _asBool(val);
          _handlers[i].toggleCb(on);
          set(channel.c_str(), on);
        }
        break;
      case HandlerKind::TRIGGER:
        if (_handlers[i].triggerCb) _handlers[i].triggerCb();
        break;
      case HandlerKind::SLIDER:
        if (_handlers[i].sliderCb) {
          float num = val.as<float>();
          _handlers[i].sliderCb(num);
          set(channel.c_str(), num);
        }
        break;
      case HandlerKind::TEXT:
        if (_handlers[i].textCb) {
          String txt = val.as<String>();
          _handlers[i].textCb(txt);
          set(channel.c_str(), txt);
        }
        break;
    }
  }
  if (id.length() > 0) _rememberCommand(id);
  _queueAck(id, handled, handled ? "" : "No handler registered");
}

void NexHubIoT::_dispatchCommands(JsonArrayConst cmds) {
  if (cmds.isNull()) return;
  for (JsonObjectConst cmd : cmds) {
    String id = cmd["id"] | "";
    String ch = cmd["channel"] | "";
    if (ch.length() == 0) continue;
    _dispatchCommand(id, ch, cmd["value"]);
  }
}

void NexHubIoT::loop() {
  uint32_t now = millis();

#if NEXHUB_IOT_HAS_SETUP
  if (_setupActive) {
    _setupLoop(now);
    now = millis();
  }
#endif

  bool connected = isConnected();
  _updateStatusLed(now, connected);

  if (!_wifiStateKnown || connected != _wasWifiConnected) {
    _wifiStateKnown = true;
    _wasWifiConnected = connected;
    if (connected) {
      _wifiDisconnectedSinceMs = 0;
      _consecutiveFailures = 0;
      IPAddress ip = WiFi.localIP();
      _log(
        "Wi-Fi connected, IP: " + String(ip[0]) + "." + String(ip[1]) + "." +
        String(ip[2]) + "." + String(ip[3]) + ", RSSI: " + String(wifiRSSI()) + " dBm"
      );
    } else {
      _wifiDisconnectedSinceMs = now ? now : 1;
      _serverReachable = false;
#if NEXHUB_IOT_HAS_PUSH
      _pushDisconnect();
#endif
      _log("Wi-Fi disconnected");
    }
    if (_wifiChangeCb) _wifiChangeCb(connected);
  }

  if (!connected) {
    _snapshotHistory(now);
#if NEXHUB_IOT_HAS_SETUP
    // Wi-Fi gone for a long time (new router, changed password): open the setup page by itself.
    if (
      _setupConfigured && !_setupActive && _setupFallbackMs > 0 && _wifiDisconnectedSinceMs != 0 &&
      (now - _wifiDisconnectedSinceMs) >= _setupFallbackMs
    ) {
      _openSetup(false);
    }
  #if defined(ARDUINO_ARCH_RP2040)
    if (_setupActive) return;  // the Pico W radio serves the setup page instead of retrying
  #endif
#endif
    // Non-blocking auto-reconnect when Wi-Fi drops.
    uint32_t retryEvery = _wifiReconnectIntervalMs;
#if NEXHUB_IOT_HAS_SETUP && (defined(ESP32) || defined(ESP8266))
    if (_setupActive) {
      // Each attempt moves the radio off the setup network's channel, which can
      // drop the phone from the page: never while a phone is connected, and rarely otherwise.
      if (WiFi.softAPgetStationNum() > 0) return;
      if (retryEvery < 120000) retryEvery = 120000;
    }
#endif
    if (
      _wifiSsid.length() > 0 &&
      (now - _wifiDisconnectedSinceMs) >= retryEvery &&
      (_lastWifiAttemptMs == 0 || (now - _lastWifiAttemptMs) >= retryEvery)
    ) {
      _lastWifiAttemptMs = now ? now : 1;
      _log("Reconnecting Wi-Fi...");
    #if defined(ESP32)
      WiFi.disconnect(false);
    #else
      WiFi.disconnect();
    #endif
      WiFi.begin(_wifiSsid.c_str(), _wifiPass.c_str());
    }
    return;
  }

  // Wi-Fi is up but the server is not answering: keep readings for later.
  if (!_serverReachable && _consecutiveFailures > 0) {
    _snapshotHistory(now);
  }

#if NEXHUB_IOT_HAS_PUSH
  _pushLoop(now);
#endif

  // Exponential back-off up to 60 s on repeated errors, but never faster than the
  // normal interval (a server that slowed a board down must not get more requests
  // when it fails) and never sooner than the server's retry_after_ms.
  uint32_t backoff = _syncIntervalMs;
  if (_consecutiveFailures > 0) {
    uint8_t shift = _consecutiveFailures > 4 ? 4 : _consecutiveFailures;
    uint32_t grown = _syncIntervalMs << shift;
    if (grown > 60000) grown = 60000;
    if (grown > backoff) backoff = grown;
    if (_retryAfterMs > backoff) backoff = _retryAfterMs;
  }

  uint32_t sinceLast = now - _lastSyncMs;
  bool due = (_lastSyncMs == 0 || sinceLast >= backoff);
  bool early = _consecutiveFailures == 0 && _lastSyncMs != 0 && (
    (_eventPending && sinceLast >= NEXHUB_IOT_EVENT_GAP_MS) ||
    (_ackSyncPending && sinceLast >= NEXHUB_IOT_FOLLOW_UP_GAP_MS)
  );
  if (!due && !early) return;

  const char* reason = !_bootSyncDone ? "boot" : (_eventPending ? "event" : (_ackSyncPending ? "ack" : "interval"));
  bool wasEvent = _eventPending;
  _eventPending = false;
  _ackSyncPending = false;
  _lastSyncMs = now ? now : 1;
  if (_sync(reason)) {
    _bootSyncDone = true;
  } else if (wasEvent) {
    _eventPending = true;  // still important: send it as an event once the server answers
  }
}

String NexHubIoT::_pingUrl() const {
  if (_endpoint.endsWith("/sync/")) {
    return _endpoint.substring(0, _endpoint.length() - 6) + "/ping/";
  }
  if (_endpoint.endsWith("/sync")) {
    return _endpoint.substring(0, _endpoint.length() - 5) + "/ping";
  }
  // Any other endpoint: stay on the same server, so the token never goes to another host.
  int schemeEnd = _endpoint.indexOf("://");
  int hostStart = schemeEnd >= 0 ? schemeEnd + 3 : 0;
  int slash = _endpoint.indexOf('/', hostStart);
  String origin = slash >= 0 ? _endpoint.substring(0, slash) : _endpoint;
  return origin + "/api/v1/iot/ping/";
}

String NexHubIoT::_clientHeader() const {
  return String("NexHubIoT-Arduino/") + NEXHUB_IOT_VERSION + " (" + NEXHUB_IOT_BOARD + ")";
}

bool NexHubIoT::ping(uint32_t* latencyMs) {
  if (_token.length() == 0) {
    _lastError = "No device token";
    return false;
  }
  if (!isConnected()) {
    _lastError = "Wi-Fi not connected";
    return false;
  }
  if (!_insecureTls && !_ensureTime()) {
    return false;
  }
  String url = _pingUrl();
  if (_fwVersion.length() > 0) {
    url += (url.indexOf('?') >= 0 ? "&fw=" : "?fw=") + _fwVersion;
  }
  uint32_t t0 = millis();
  String response;
  bool ok = _httpRequest("GET", url, "", response);
  uint32_t elapsed = millis() - t0;
  if (latencyMs) *latencyMs = elapsed;
  if (ok) {
    _consecutiveFailures = 0;
    _lastError = "";
    _log("Ping OK (" + String(elapsed) + " ms)");
    return true;
  }
  return false;
}

bool NexHubIoT::syncNow() {
  bool ok = _sync(_bootSyncDone ? "interval" : "boot");
  if (ok) _bootSyncDone = true;
  return ok;
}

void NexHubIoT::_addNetwork(JsonDocument& doc) const {
  JsonObject net = doc["net"].to<JsonObject>();
  net["rssi"] = wifiRSSI();
  String mac = macAddress();
  if (mac.length() > 0) net["mac"] = mac;
  IPAddress ip = WiFi.localIP();
  net["ip"] = String(ip[0]) + "." + String(ip[1]) + "." + String(ip[2]) + "." + String(ip[3]);
}

void NexHubIoT::_readServerInfo(JsonObjectConst data) {
  uint8_t features = 0;
  JsonArrayConst list = data["features"];
  if (!list.isNull()) {
    for (JsonVariantConst v : list) {
      const char* name = v.as<const char*>();
      if (!name) continue;
      if (strcmp(name, "events") == 0) features |= FEATURE_EVENTS;
      else if (strcmp(name, "history") == 0) features |= FEATURE_HISTORY;
      else if (strcmp(name, "push") == 0) features |= FEATURE_PUSH;
    }
  }
  _features = features;
  uint32_t maxBody = data["max_body"] | 4096UL;
  if (maxBody < 1024) maxBody = 1024;
  if (maxBody > 65535) maxBody = 65535;
  _maxBody = static_cast<uint16_t>(maxBody);

#if NEXHUB_IOT_HAS_PUSH
  JsonObjectConst mqtt = data["push"]["mqtt"];
  if (_pushEnabled && (_features & FEATURE_PUSH) && !mqtt.isNull()) {
    _configurePush(mqtt);
  } else {
    _pushStop();
  }
#endif
}

// One round-trip of PROTOCOL.md §2: values, acknowledgements, network facts and
// (when the server supports it) offline history out; commands and settings in.
bool NexHubIoT::_sync(const char* reason) {
  if (_token.length() == 0) {
    _lastError = "No device token";
    return false;
  }
  if (!isConnected()) {
    _lastError = "Wi-Fi not connected";
    return false;
  }
  if (!_insecureTls && !_ensureTime()) {
    _noteFailure();
    return false;
  }

  const bool historyKnown = (_features & FEATURE_HISTORY) != 0;  // before this reply updates it
  JsonDocument reqDoc;
  reqDoc["fw"] = _fwVersion;
  if (reason && strcmp(reason, "interval") != 0) reqDoc["reason"] = reason;
  JsonObject stateObj = reqDoc["state"].to<JsonObject>();
  for (uint8_t i = 0; i < _stateCount; i++) {
    switch (_state[i].kind) {
      case ValueKind::NUMBER: stateObj[_state[i].key] = _state[i].numVal; break;
      case ValueKind::BOOL:   stateObj[_state[i].key] = _state[i].boolVal; break;
      case ValueKind::TEXT:   stateObj[_state[i].key] = _state[i].strVal; break;
      default: break;
    }
  }
  if (_ackCount > 0) {
    JsonArray acksArr = reqDoc["acks"].to<JsonArray>();
    for (uint8_t i = 0; i < _ackCount; i++) {
      JsonObject a = acksArr.add<JsonObject>();
      a["id"] = _acks[i].id;
      a["ok"] = _acks[i].ok;
      if (_acks[i].error.length() > 0) a["error"] = _acks[i].error;
    }
  }
  if (_reportNetwork) _addNetwork(reqDoc);

  uint8_t historySent = 0;
  if ((_features & FEATURE_HISTORY) && _historyCount > 0) {
    size_t budget = _maxBody > 512 ? _maxBody - 256 : _maxBody;  // headroom for escaping and rounding
    historySent = _addHistory(reqDoc, budget);
  }

  String body;
  serializeJson(reqDoc, body);
  reqDoc.clear();

  String response;
  if (!_postJson(body, response)) {
    _noteFailure();
    // A 4xx answer means the server is there (wrong token, bad value): only network trouble and 5xx keep history.
    _serverReachable = (_lastHttpStatus >= 400 && _lastHttpStatus < 500);
    _retryAfterMs = 0;
    if (_lastHttpStatus > 0) _readErrorBody(response);
    if (_lastHttpStatus == 413 && historySent > 0) {
      if (_historyBatch > 1) {
        _historyBatch = _historyBatch / 2;
      } else {
        // The server refuses even one saved reading, so it never will take it.
        _log("Server refused a saved reading as too large; dropping it");
        _dropHistory(historySent);
      }
    }
    return false;
  }
  _consecutiveFailures = 0;
  _retryAfterMs = 0;
  _ackCount = 0;
  _lastError = "";
  _serverReachable = true;
  _lastSnapshotMs = 0;
  if (historySent > 0) _dropHistory(historySent);
  if (_historyCount == 0) _historyBatch = 20;  // backlog sent: back to full batches

  JsonDocument resDoc;
  DeserializationError err = deserializeJson(resDoc, response);
  if (err) {
    _log(String("JSON parse error: ") + err.c_str());
    return true;  // the server accepted the request; nothing to apply
  }

  JsonObjectConst data = resDoc["data"];
  if (data.isNull()) return true;

  uint32_t serverTime = data["server_time"] | 0UL;
  if (serverTime > static_cast<uint32_t>(NEXHUB_IOT_MIN_VALID_TIME)) {
    _serverTime = serverTime;
    _serverTimeAtMs = millis();
  }

  uint32_t nextMs = data["next_sync_ms"] | _syncIntervalMs;
  if (nextMs >= 1000 && nextMs <= 3600000) {
    _syncIntervalMs = nextMs;
  }
  _readServerInfo(data);

  if (_historyCount > 0) {
    if (_features & FEATURE_HISTORY) {
      // More saved readings: send the next part soon, but only when this request
      // carried some (or did not yet know the server takes them). Otherwise they
      // wait for the normal interval, so a backlog that does not fit cannot make
      // the board sync every second.
      if (historySent > 0 || !historyKnown) _ackSyncPending = true;
    } else {
      _log("Server does not take offline history; dropping " + String(_historyCount) + " saved readings");
      _dropHistory(_historyCount);
    }
  }

  _dispatchCommands(data["commands"]);
  if (_ackCount > 0) _ackSyncPending = true;  // report results without waiting a full interval

  if (_restoreDesired && !_desiredRestored) {
    _desiredRestored = true;  // once per start-up, so local changes are never overridden
    _applyDesiredState(data["desired"]);
  }
  return true;
}

// Apply the last switch / slider / text values set from the server, once after
// start-up. Values the board already reports (or that a command just set) are
// left alone.
void NexHubIoT::_applyDesiredState(JsonObjectConst desired) {
  if (desired.isNull()) return;
  for (uint8_t i = 0; i < _handlerCount; i++) {
    HandlerSlot& h = _handlers[i];
    if (h.kind == HandlerKind::TRIGGER) continue;
    JsonVariantConst val = desired[h.key];
    if (val.isNull()) continue;

    StateSlot* current = nullptr;
    for (uint8_t j = 0; j < _stateCount; j++) {
      if (_state[j].key == h.key) { current = &_state[j]; break; }
    }

    if (h.kind == HandlerKind::TOGGLE && h.toggleCb) {
      bool on = _asBool(val);
      if (current && current->kind == ValueKind::BOOL && current->boolVal == on) continue;
      _log("Restoring " + h.key);
      h.toggleCb(on);
      set(h.key.c_str(), on);
    } else if (h.kind == HandlerKind::SLIDER && h.sliderCb) {
      float num = val.as<float>();
      if (current && current->kind == ValueKind::NUMBER && fabs(current->numVal - num) < 1e-6) continue;
      _log("Restoring " + h.key);
      h.sliderCb(num);
      set(h.key.c_str(), num);
    } else if (h.kind == HandlerKind::TEXT && h.textCb) {
      String txt = val.as<String>();
      if (current && current->kind == ValueKind::TEXT && current->strVal == txt) continue;
      _log("Restoring " + h.key);
      h.textCb(txt);
      set(h.key.c_str(), txt);
    }
  }
}

bool NexHubIoT::_postJson(const String& body, String& responseOut) {
  return _httpRequest("POST", _endpoint, body, responseOut);
}

bool NexHubIoT::_httpRequest(const char* method, const String& urlIn, const String& body, String& responseOut) {
  if (_insecureTls && !_insecureWarned) {
    _insecureWarned = true;
    Serial.println("[NexHubIoT] WARNING: certificate check is OFF (setInsecureTLS). Use only for local testing.");
  }
  bool isGet = (method && strcmp(method, "GET") == 0);
  responseOut = "";

#if defined(ESP32)
  WiFiClientSecure client;
  if (_insecureTls) {
    client.setInsecure();
  } else {
    client.setCACert(_caCert ? _caCert : NEXHUB_IOT_ROOT_CA);
  }
  HTTPClient http;
  if (!http.begin(client, urlIn)) {
    _lastError = "Bad endpoint URL";
    return false;
  }
  http.setTimeout(10000);
  http.addHeader("Authorization", "Bearer " + _token);
  http.addHeader("X-NexHub-Client", _clientHeader());
  if (!isGet) {
    http.addHeader("Content-Type", "application/json");
  }
  _lastHttpStatus = isGet ? http.GET() : http.POST(body);
  if (_lastHttpStatus >= 200 && _lastHttpStatus < 300) {
    responseOut = http.getString();
    http.end();
    return true;
  }
  if (_lastHttpStatus > 0) {
    responseOut = http.getString();  // error replies carry a message and retry_after_ms
  }
  if (_lastHttpStatus < 0) {
    char buf[96] = {0};
    int code = client.lastError(buf, sizeof(buf));
    _lastError = code ? String("TLS failed (certificate or network): ") + buf : String("Connection failed: ") + http.errorToString(_lastHttpStatus);
  } else {
    _lastError = "HTTP " + String(_lastHttpStatus);
  }
  _log(_lastError);
  http.end();
  return false;

#elif defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)
  BearSSL::WiFiClientSecure client;
  if (_insecureTls) {
    client.setInsecure();
  } else {
    client.setTrustAnchors(_trustAnchorList());
  }
  HTTPClient http;
  if (!http.begin(client, urlIn)) {
    _lastError = "Bad endpoint URL";
    return false;
  }
  http.setTimeout(10000);
  http.addHeader("Authorization", "Bearer " + _token);
  http.addHeader("X-NexHub-Client", _clientHeader());
  if (!isGet) {
    http.addHeader("Content-Type", "application/json");
  }
  _lastHttpStatus = isGet ? http.GET() : http.POST(body);
  if (_lastHttpStatus >= 200 && _lastHttpStatus < 300) {
    responseOut = http.getString();
    http.end();
    return true;
  }
  if (_lastHttpStatus > 0) {
    responseOut = http.getString();  // error replies carry a message and retry_after_ms
  }
  if (_lastHttpStatus < 0) {
    char buf[96] = {0};
    int code = client.getLastSSLError(buf, sizeof(buf));
    _lastError = code ? String("TLS failed (certificate or network): ") + buf : String("Connection failed: ") + http.errorToString(_lastHttpStatus);
  } else {
    _lastError = "HTTP " + String(_lastHttpStatus);
  }
  _log(_lastError);
  http.end();
  return false;

#elif defined(ARDUINO_UNOR4_WIFI)
  // The UNO R4 WiFi's Wi-Fi module checks certificates against its own built-in
  // root store; setCACert() narrows it to your roots.
  String url = urlIn;
  if (url.startsWith("https://")) url.remove(0, 8);
  int slashIdx = url.indexOf('/');
  String hostHeader = slashIdx >= 0 ? url.substring(0, slashIdx) : url;
  String path = slashIdx >= 0 ? url.substring(slashIdx) : "/";
  String host = hostHeader;
  uint16_t port = 443;
  int colonIdx = host.indexOf(':');
  if (colonIdx >= 0) {
    long p = host.substring(colonIdx + 1).toInt();
    if (p > 0 && p <= 65535) port = static_cast<uint16_t>(p);
    host = host.substring(0, colonIdx);
  }

  WiFiSSLClient client;
  if (_caCert && !_insecureTls) client.setCACert(_caCert);
  if (!client.connect(host.c_str(), port)) {
    _lastHttpStatus = -1;
    _lastError = "TLS connection failed (certificate or network)";
    _log(_lastError);
    return false;
  }
  // HTTP/1.0 so the reply is never chunked (this parser reads a plain body).
  client.print(String(isGet ? "GET " : "POST ") + path + " HTTP/1.0\r\n");
  client.print("Host: " + hostHeader + "\r\n");
  client.print("Authorization: Bearer " + _token + "\r\n");
  client.print("X-NexHub-Client: " + _clientHeader() + "\r\n");
  if (!isGet) {
    client.print("Content-Type: application/json\r\n");
    client.print("Content-Length: " + String(body.length()) + "\r\n");
  }
  client.print("Connection: close\r\n\r\n");
  if (!isGet) {
    client.print(body);
  }

  uint32_t start = millis();
  while (!client.available() && (millis() - start) < 10000) delay(10);

  String statusLine = client.readStringUntil('\n');
  int sp1 = statusLine.indexOf(' ');
  _lastHttpStatus = sp1 > 0 ? statusLine.substring(sp1 + 1, sp1 + 4).toInt() : -1;

  // Skip headers. The server may already have closed the connection (HTTP/1.0,
  // Connection: close) with the reply still buffered, so keep reading what is there.
  while (client.connected() || client.available()) {
    String line = client.readStringUntil('\n');
    if (line == "\r" || line.length() == 0) break;
    if ((millis() - start) > 15000) break;
  }
  responseOut = "";
  while (client.connected() || client.available()) {
    while (client.available()) responseOut += (char)client.read();
    if ((millis() - start) > 15000) break;
  }
  client.stop();
  if (_lastHttpStatus == 0) _lastHttpStatus = -1;  // no status line (timed out)
  bool ok = (_lastHttpStatus >= 200 && _lastHttpStatus < 300);
  if (!ok) {
    _lastError = "HTTP " + String(_lastHttpStatus);
    _log(_lastError);
  }
  return ok;
#endif
}

void NexHubIoT::_log(const String& msg) const {
  if (_debug) {
    Serial.print("[NexHubIoT] ");
    Serial.println(msg);
  }
}
