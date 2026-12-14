#include "NexHubIoT.h"
#include "NexHubIoTCerts.h"

#if defined(ESP8266) && !defined(NEXHUB_IOT_FULL_CA_BUNDLE)
  #define NEXHUB_IOT_ROOT_CA NEXHUB_IOT_ROOT_CA_LIGHT
#else
  #define NEXHUB_IOT_ROOT_CA NEXHUB_IOT_ROOT_CA_FULL
#endif

// Any date after 2023-11-14 means the clock was set (boards boot in 1970 or 2021).
static const time_t NEXHUB_IOT_MIN_VALID_TIME = 1700000000;

NexHubIoT::NexHubIoT(const char* deviceToken, const char* endpoint)
    : _token(deviceToken ? deviceToken : ""),
      _endpoint(endpoint ? endpoint : NEXHUB_IOT_DEFAULT_ENDPOINT) {}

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

void NexHubIoT::setCACert(const char* rootCAPem) {
  _caCert = rootCAPem;
#if defined(ESP8266) || defined(ARDUINO_ARCH_RP2040)
  delete _trustAnchors;  // re-parsed with the new roots on the next sync
  _trustAnchors = nullptr;
#endif
}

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
  if (_ackCount >= NEXHUB_IOT_MAX_ACKS) return;
  _acks[_ackCount].id = id;
  _acks[_ackCount].ok = ok;
  _acks[_ackCount].error = error;
  _ackCount++;
}

void NexHubIoT::_dispatchCommand(const String& id, const String& channel, JsonVariantConst val) {
  bool handled = false;
  for (uint8_t i = 0; i < _handlerCount; i++) {
    if (_handlers[i].key != channel) continue;
    handled = true;
    switch (_handlers[i].kind) {
      case HandlerKind::TOGGLE:
        if (_handlers[i].toggleCb) {
          bool on = val.as<bool>();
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
  _queueAck(id, handled, handled ? "" : "No handler registered");
}

void NexHubIoT::loop() {
  uint32_t now = millis();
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
      _wifiDisconnectedSinceMs = now;
      _log("Wi-Fi disconnected");
    }
    if (_wifiChangeCb) _wifiChangeCb(connected);
  }

  // Non-blocking auto-reconnect when Wi-Fi drops.
  if (!connected) {
    if (
      _wifiSsid.length() > 0 &&
      (now - _wifiDisconnectedSinceMs) >= _wifiReconnectIntervalMs &&
      (_lastWifiAttemptMs == 0 || (now - _lastWifiAttemptMs) >= _wifiReconnectIntervalMs)
    ) {
      _lastWifiAttemptMs = now;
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

  // Exponential back-off up to 60s on repeated HTTP errors.
  uint32_t backoff = _syncIntervalMs;
  if (_consecutiveFailures > 0) {
    uint8_t shift = _consecutiveFailures > 4 ? 4 : _consecutiveFailures;
    backoff = _syncIntervalMs << shift;
    if (backoff > 60000) backoff = 60000;
  }

  if (_lastSyncMs == 0 || (now - _lastSyncMs) >= backoff) {
    _lastSyncMs = now;
    syncNow();
  }
}

String NexHubIoT::_pingUrl() const {
  if (_endpoint.endsWith("/sync/")) {
    return _endpoint.substring(0, _endpoint.length() - 6) + "/ping/";
  }
  if (_endpoint.endsWith("/sync")) {
    return _endpoint.substring(0, _endpoint.length() - 5) + "/ping";
  }
  return String("https://my.govalid.org/api/v1/iot/ping/");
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
  if (_token.length() == 0) {
    _lastError = "No device token";
    return false;
  }
  if (!isConnected()) {
    _lastError = "Wi-Fi not connected";
    return false;
  }
  if (!_insecureTls && !_ensureTime()) {
    _consecutiveFailures++;
    return false;
  }

  JsonDocument reqDoc;
  reqDoc["fw"] = _fwVersion;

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

  String body;
  serializeJson(reqDoc, body);

  String response;
  if (!_postJson(body, response)) {
    _consecutiveFailures++;
    return false;
  }

  _consecutiveFailures = 0;
  _ackCount = 0;
  _lastError = "";

  JsonDocument resDoc;
  DeserializationError err = deserializeJson(resDoc, response);
  if (err) {
    _log(String("JSON parse error: ") + err.c_str());
    return false;
  }

  JsonObjectConst data = resDoc["data"];
  if (data.isNull()) return true;

  uint32_t nextMs = data["next_sync_ms"] | _syncIntervalMs;
  if (nextMs >= 1000 && nextMs <= 3600000) {
    _syncIntervalMs = nextMs;
  }

  JsonArrayConst cmds = data["commands"];
  if (!cmds.isNull()) {
    for (JsonObjectConst cmd : cmds) {
      String id = cmd["id"].as<String>();
      String ch = cmd["channel"].as<String>();
      _dispatchCommand(id, ch, cmd["value"]);
    }
  }

  if (_restoreDesired && !_desiredRestored) {
    _desiredRestored = true;  // once per start-up, so local changes are never overridden
    _applyDesiredState(data["desired"]);
  }
  return true;
}

// Apply the last switch / slider / text values set from NexHub, once after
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
      bool on = val.as<bool>();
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
  if (!isGet) {
    http.addHeader("Content-Type", "application/json");
  }
  _lastHttpStatus = isGet ? http.GET() : http.POST(body);
  if (_lastHttpStatus >= 200 && _lastHttpStatus < 300) {
    responseOut = http.getString();
    http.end();
    return true;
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
    if (!_trustAnchors) _trustAnchors = new BearSSL::X509List(_caCert ? _caCert : NEXHUB_IOT_ROOT_CA);
    client.setTrustAnchors(_trustAnchors);
  }
  HTTPClient http;
  if (!http.begin(client, urlIn)) {
    _lastError = "Bad endpoint URL";
    return false;
  }
  http.setTimeout(10000);
  http.addHeader("Authorization", "Bearer " + _token);
  if (!isGet) {
    http.addHeader("Content-Type", "application/json");
  }
  _lastHttpStatus = isGet ? http.GET() : http.POST(body);
  if (_lastHttpStatus >= 200 && _lastHttpStatus < 300) {
    responseOut = http.getString();
    http.end();
    return true;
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
  String host = slashIdx >= 0 ? url.substring(0, slashIdx) : url;
  String path = slashIdx >= 0 ? url.substring(slashIdx) : "/";

  WiFiSSLClient client;
  if (_caCert && !_insecureTls) client.setCACert(_caCert);
  if (!client.connect(host.c_str(), 443)) {
    _lastHttpStatus = -1;
    _lastError = "TLS connection failed (certificate or network)";
    _log(_lastError);
    return false;
  }
  // HTTP/1.0 so the reply is never chunked (this parser reads a plain body).
  client.print(String(isGet ? "GET " : "POST ") + path + " HTTP/1.0\r\n");
  client.print("Host: " + host + "\r\n");
  client.print("Authorization: Bearer " + _token + "\r\n");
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

  // Skip headers
  while (client.connected()) {
    String line = client.readStringUntil('\n');
    if (line == "\r" || line.length() == 0) break;
  }
  responseOut = "";
  while (client.connected() || client.available()) {
    while (client.available()) responseOut += (char)client.read();
    if ((millis() - start) > 15000) break;
  }
  client.stop();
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
