#include "NexHubIoT.h"

NexHubIoT::NexHubIoT(const char* deviceToken, const char* endpoint)
    : _token(deviceToken ? deviceToken : ""),
      _endpoint(endpoint ? endpoint : NEXHUB_IOT_DEFAULT_ENDPOINT) {}

bool NexHubIoT::connectWiFi(const char* ssid, const char* password, uint32_t timeoutMs) {
  _wifiSsid = ssid ? ssid : "";
  _wifiPass = password ? password : "";
  if (_wifiSsid.length() == 0) return false;

  _log("Connecting to Wi-Fi: " + _wifiSsid);
#if defined(ESP32) || defined(ESP8266)
  WiFi.mode(WIFI_STA);
#endif
  WiFi.begin(_wifiSsid.c_str(), _wifiPass.c_str());

  uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED && (millis() - start) < timeoutMs) {
    delay(200);
  }
  bool ok = (WiFi.status() == WL_CONNECTED);
  _log(ok ? "Wi-Fi connected" : "Wi-Fi connection timed out");
  return ok;
}

void NexHubIoT::setFirmwareVersion(const char* version) {
  if (version) _fwVersion = version;
}

void NexHubIoT::setSyncInterval(uint32_t intervalMs) {
  _syncIntervalMs = intervalMs < 1000 ? 1000 : intervalMs;
}

void NexHubIoT::setCACert(const char* rootCAPem) {
  _caCert = rootCAPem;
}

void NexHubIoT::setInsecureTLS(bool insecure) {
  _insecureTls = insecure;
}

void NexHubIoT::setDebug(bool enabled) {
  _debug = enabled;
}

bool NexHubIoT::isConnected() const {
  return WiFi.status() == WL_CONNECTED;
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

  // Auto-reconnect Wi-Fi if dropped.
  if (WiFi.status() != WL_CONNECTED) {
    if (_wifiSsid.length() > 0 && (now - _lastWifiAttemptMs) >= 10000) {
      _lastWifiAttemptMs = now;
      _log("Reconnecting Wi-Fi...");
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

bool NexHubIoT::syncNow() {
  if (!isConnected() || _token.length() == 0) return false;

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
  return true;
}

bool NexHubIoT::_postJson(const String& body, String& responseOut) {
#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)
  WiFiClientSecure client;
  if (_caCert) {
    client.setCACert(_caCert);
  } else if (_insecureTls) {
    client.setInsecure();
  } else {
    // Tip: call hub.setCACert(ROOT_CA_PEM) in production for strict CA pinning.
    client.setInsecure();
  }
  HTTPClient http;
  if (!http.begin(client, _endpoint)) return false;
  http.setTimeout(10000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + _token);
  _lastHttpStatus = http.POST(body);
  if (_lastHttpStatus >= 200 && _lastHttpStatus < 300) {
    responseOut = http.getString();
    http.end();
    return true;
  }
  _log("HTTP error: " + String(_lastHttpStatus));
  http.end();
  return false;

#elif defined(ESP8266)
  BearSSL::WiFiClientSecure client;
  BearSSL::X509List cert(_caCert ? _caCert : "");
  if (_caCert) {
    client.setTrustAnchors(&cert);
  } else {
    client.setInsecure();
  }
  HTTPClient http;
  if (!http.begin(client, _endpoint)) return false;
  http.setTimeout(10000);
  http.addHeader("Content-Type", "application/json");
  http.addHeader("Authorization", "Bearer " + _token);
  _lastHttpStatus = http.POST(body);
  if (_lastHttpStatus >= 200 && _lastHttpStatus < 300) {
    responseOut = http.getString();
    http.end();
    return true;
  }
  _log("HTTP error: " + String(_lastHttpStatus));
  http.end();
  return false;

#elif defined(ARDUINO_UNOR4_WIFI)
  // Minimal HTTPS POST over WiFiSSLClient (UNO R4 WiFi includes built-in root CA bundle).
  String url = _endpoint;
  if (url.startsWith("https://")) url.remove(0, 8);
  int slashIdx = url.indexOf('/');
  String host = slashIdx >= 0 ? url.substring(0, slashIdx) : url;
  String path = slashIdx >= 0 ? url.substring(slashIdx) : "/";

  WiFiSSLClient client;
  if (!client.connect(host.c_str(), 443)) {
    _lastHttpStatus = -1;
    return false;
  }
  client.print("POST " + path + " HTTP/1.1\r\n");
  client.print("Host: " + host + "\r\n");
  client.print("Authorization: Bearer " + _token + "\r\n");
  client.print("Content-Type: application/json\r\n");
  client.print("Content-Length: " + String(body.length()) + "\r\n");
  client.print("Connection: close\r\n\r\n");
  client.print(body);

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
  while (client.available()) responseOut += (char)client.read();
  client.stop();
  return (_lastHttpStatus >= 200 && _lastHttpStatus < 300);
#endif
}

void NexHubIoT::_log(const String& msg) const {
  if (_debug) {
    Serial.print("[NexHubIoT] ");
    Serial.println(msg);
  }
}
