// Instant commands over MQTT (PROTOCOL.md §4).
// Active on ESP32 and Raspberry Pi Pico W when PubSubClient (>= 2.8) is
// included above NexHubIoT.h and NEXHUB_IOT_DISABLE_PUSH is not defined.
#include "NexHubIoT.h"

#if NEXHUB_IOT_HAS_PUSH
NexHubIoT* NexHubIoT::_pushInstance = nullptr;

// A connection attempt holds up the sketch, so keep it short and, on networks that
// block the MQTT port, try less and less often. Polling carries on meanwhile.
static const uint32_t NEXHUB_IOT_PUSH_CONNECT_MS     = 5000;
static const uint32_t NEXHUB_IOT_PUSH_BACKOFF_MIN_MS = 5000;
static const uint32_t NEXHUB_IOT_PUSH_BACKOFF_MAX_MS = 600000;
#endif

void NexHubIoT::setPushEnabled(bool enabled) {
  _pushEnabled = enabled;
#if NEXHUB_IOT_HAS_PUSH
  if (!enabled) _pushStop();
#endif
}

bool NexHubIoT::pushConnected() {
#if NEXHUB_IOT_HAS_PUSH
  return _mqtt.connected();
#else
  return false;
#endif
}

#if NEXHUB_IOT_HAS_PUSH

void NexHubIoT::_configurePush(JsonObjectConst mqtt) {
  String host = mqtt["host"] | "";
  uint16_t port = mqtt["port"] | 8883;
  String user = mqtt["username"] | "";
  String topic = mqtt["topic"] | "";
  String statusTopic = mqtt["status_topic"] | "";
  uint16_t keepAlive = mqtt["keepalive"] | 60;
  if (keepAlive < 15) keepAlive = 15;
  if (keepAlive > 300) keepAlive = 300;

  if (host.length() == 0 || port == 0 || user.length() == 0 || topic.length() == 0) {
    _pushStop();
    return;
  }

  bool changed = !_pushConfigured ||
                 host != _pushHost ||
                 port != _pushPort ||
                 user != _pushUser ||
                 topic != _pushTopic ||
                 statusTopic != _pushStatusTopic ||
                 keepAlive != _pushKeepAlive;

  if (changed && _mqtt.connected()) {
    _pushDisconnect();
  }

  _pushHost = host;
  _pushPort = port;
  _pushUser = user;
  _pushTopic = topic;
  _pushStatusTopic = statusTopic;
  _pushKeepAlive = keepAlive;
  _pushConfigured = true;
  _pushInstance = this;

  _mqtt.setClient(_pushTls);
  _mqtt.setServer(_pushHost.c_str(), _pushPort);
  _mqtt.setBufferSize(1536);
  _mqtt.setKeepAlive(_pushKeepAlive);
  _mqtt.setSocketTimeout(5);
  _mqtt.setCallback(_pushCallback);

  if (changed) {
    _pushLastAttemptMs = 0;
    _pushBackoffMs = NEXHUB_IOT_PUSH_BACKOFF_MIN_MS;
    _pushWasUp = false;
  }
}

void NexHubIoT::_pushDisconnect() {
  if (_mqtt.connected()) {
    _mqtt.disconnect();
  }
  _pushTls.stop();
  _pushUp = false;
}

void NexHubIoT::_pushStop() {
  _pushDisconnect();
  _pushConfigured = false;
  if (_pushInstance == this) {
    _pushInstance = nullptr;
  }
}

// Wait longer before the next attempt; counted from the end of the failed one.
void NexHubIoT::_pushFailed(uint32_t now) {
  _pushLastAttemptMs = now ? now : 1;
  _pushBackoffMs = _pushBackoffMs * 2;
  if (_pushBackoffMs > NEXHUB_IOT_PUSH_BACKOFF_MAX_MS) _pushBackoffMs = NEXHUB_IOT_PUSH_BACKOFF_MAX_MS;
}

void NexHubIoT::_pushLoop(uint32_t now) {
  if (!_pushEnabled || !_pushConfigured || !isConnected()) {
    if (_mqtt.connected()) _pushDisconnect();
    return;
  }
  if (_mqtt.connected()) {
    _mqtt.loop();
    return;
  }
  if (_pushUp) {
    // Just lost. A connection that keeps dropping straight away counts as a failure.
    _pushUp = false;
    _log("MQTT push connection lost");
    if ((now - _pushUpSinceMs) < 60000) {
      _pushFailed(now);
    } else {
      _pushBackoffMs = NEXHUB_IOT_PUSH_BACKOFF_MIN_MS;
    }
  }
  if (_token.length() == 0) return;
  if (!_insecureTls && !timeIsSet()) return;  // wait until NTP clock is set

  if (_pushLastAttemptMs != 0 && (now - _pushLastAttemptMs) < _pushBackoffMs) {
    return;
  }
  _pushLastAttemptMs = now ? now : 1;

#if defined(ESP32)
  if (_insecureTls) {
    _pushTls.setInsecure();
  } else {
    _pushTls.setCACert(_caCert ? _caCert : defaultRootCA());
  }
  _pushTls.setHandshakeTimeout(10);  // seconds
  #if defined(ESP_ARDUINO_VERSION_MAJOR) && ESP_ARDUINO_VERSION_MAJOR >= 3
  _pushTls.setConnectionTimeout(NEXHUB_IOT_PUSH_CONNECT_MS);
  #else
  _pushTls.setTimeout(NEXHUB_IOT_PUSH_CONNECT_MS / 1000);  // seconds in core 2.x
  #endif
  uint32_t suffix = esp_random() & 0xFFFF;
#else
  if (_insecureTls) {
    _pushTls.setInsecure();
  } else {
    _pushTls.setTrustAnchors(_trustAnchorList());
  }
  _pushTls.setTimeout(NEXHUB_IOT_PUSH_CONNECT_MS);
  uint32_t suffix = static_cast<uint32_t>(micros() & 0xFFFF);
#endif

  _pushInstance = this;
  _mqtt.setClient(_pushTls);
  _mqtt.setServer(_pushHost.c_str(), _pushPort);

  String prefix = _pushUser.length() > 8 ? _pushUser.substring(0, 8) : _pushUser;
  String clientId = "nxh-" + prefix + "-" + String(suffix, HEX);

  bool ok = false;
  if (_pushStatusTopic.length() > 0) {
    ok = _mqtt.connect(
      clientId.c_str(),
      _pushUser.c_str(),
      _token.c_str(),
      _pushStatusTopic.c_str(),
      1,
      false,
      "offline"
    );
  } else {
    ok = _mqtt.connect(clientId.c_str(), _pushUser.c_str(), _token.c_str());
  }

  now = millis();
  if (ok) {
    _pushUp = true;
    _pushUpSinceMs = now;
    // Commands sent while the connection was down were not pushed: fetch them now.
    if (_pushWasUp) _ackSyncPending = true;
    _pushWasUp = true;
    _mqtt.subscribe(_pushTopic.c_str(), 1);
    if (_pushStatusTopic.length() > 0) {
      _mqtt.publish(_pushStatusTopic.c_str(), "online", false);
    }
    _log("MQTT push connected (" + _pushHost + ":" + String(_pushPort) + ")");
  } else {
    _pushFailed(now);
    _log(
      "MQTT push connect failed (rc=" + String(_mqtt.state()) +
      "), retrying in " + String(_pushBackoffMs / 1000) + " s"
    );
  }
}

void NexHubIoT::_pushCallback(char* topic, uint8_t* payload, unsigned int length) {
  (void)topic;
  if (!_pushInstance || !payload || length == 0 || length > 4096) return;

  JsonDocument doc;
  DeserializationError err = deserializeJson(doc, payload, length);
  if (err) {
    _pushInstance->_log(String("MQTT push JSON error: ") + err.c_str());
    return;
  }

  JsonArrayConst cmds = doc["commands"];
  if (!cmds.isNull() && cmds.size() > 0) {
    _pushInstance->_dispatchCommands(cmds);
    _pushInstance->_ackSyncPending = true;
    _pushInstance->_log("Received " + String(cmds.size()) + " pushed command(s)");
  }
}

#endif // NEXHUB_IOT_HAS_PUSH
