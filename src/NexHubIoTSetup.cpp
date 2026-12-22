// Phone setup page (captive portal): configure Wi-Fi and device token without
// reflashing the board. Built in on ESP32, ESP8266 and Raspberry Pi Pico W.
#include "NexHubIoT.h"

#if NEXHUB_IOT_HAS_SETUP

#if defined(ESP32)
  // Use ESP-IDF NVS directly rather than <Preferences.h> (avoids an unrelated
  // Preferences.h collision in the RP2040 Earle Philhower core under PlatformIO LDF).
  #include <nvs.h>
  #include <nvs_flash.h>
#else
  // ESP8266 and Pico W: the emulated EEPROM is one 4096-byte flash sector that is
  // always erased as a whole. So read and write all of it (to keep what the sketch
  // stores there) and use its last 256 bytes. 1.3.0 and 1.3.1 used the first ones.
  #include <EEPROM.h>
  #ifndef NEXHUB_IOT_EEPROM_OFFSET
  #define NEXHUB_IOT_EEPROM_OFFSET 3840
  #endif
  static const size_t NEXHUB_IOT_EEPROM_SECTOR = 4096;
#endif

static const uint32_t NEXHUB_IOT_SETTINGS_MAGIC = 0x4E584831UL;  // "NXH1"
static const uint32_t NEXHUB_IOT_SAVE_FLUSH_MS  = 1500;

// The page closes after this long without use, and after 30 minutes in any case (so
// a phone that joins by itself cannot keep the board offline). While the saved Wi-Fi
// is unreachable the ESP32 and ESP8266 look for it in the background, so there the
// page may stay longer. The Pico W cannot, so its page gives way sooner.
static const uint32_t NEXHUB_IOT_SETUP_IDLE_MS = 300000;
#if defined(ARDUINO_ARCH_RP2040)
static const uint32_t NEXHUB_IOT_SETUP_FALLBACK_IDLE_MS = 120000;
#else
static const uint32_t NEXHUB_IOT_SETUP_FALLBACK_IDLE_MS = 600000;
#endif
static const uint32_t NEXHUB_IOT_SETUP_MAX_MS = 1800000;

namespace {

String htmlEscape(const String& raw) {
  String out;
  out.reserve(raw.length() + 16);
  for (size_t i = 0; i < raw.length(); i++) {
    char c = raw[i];
    if (c == '&') out += "&amp;";
    else if (c == '<') out += "&lt;";
    else if (c == '>') out += "&gt;";
    else if (c == '"') out += "&quot;";
    else if (c == '\'') out += "&#39;";
    else out += c;
  }
  return out;
}

String endpointHost(const String& url) {
  String s = url;
  if (s.startsWith("https://")) s.remove(0, 8);
  else if (s.startsWith("http://")) s.remove(0, 7);
  int slash = s.indexOf('/');
  return slash >= 0 ? s.substring(0, slash) : s;
}

}  // namespace

uint32_t NexHubIoT::_settingsChecksum(const SavedSettings& s) {
  // FNV-1a 32-bit over all fields except checksum.
  uint32_t h = 2166136261UL;
  const uint8_t* ptr = reinterpret_cast<const uint8_t*>(&s);
  const size_t len = offsetof(SavedSettings, checksum);
  for (size_t i = 0; i < len; i++) {
    h ^= ptr[i];
    h *= 16777619UL;
  }
  return h;
}

bool NexHubIoT::_loadSettings(SavedSettings& out) {
  auto valid = [&out]() {
    out.ssid[sizeof(out.ssid) - 1] = '\0';
    out.pass[sizeof(out.pass) - 1] = '\0';
    out.token[sizeof(out.token) - 1] = '\0';
    return out.magic == NEXHUB_IOT_SETTINGS_MAGIC && out.checksum == _settingsChecksum(out);
  };
  out = SavedSettings{};
#if defined(ESP32)
  nvs_handle_t handle = 0;
  if (nvs_open("nexhub_iot", NVS_READONLY, &handle) != ESP_OK) return false;
  size_t len = sizeof(out);
  esp_err_t err = nvs_get_blob(handle, "cfg", &out, &len);
  nvs_close(handle);
  return err == ESP_OK && len == sizeof(out) && valid();
#else
  // Our own instance: ending the global EEPROM object would discard the sketch's buffer.
  EEPROMClass store;
  store.begin(NEXHUB_IOT_EEPROM_SECTOR);
  store.get(NEXHUB_IOT_EEPROM_OFFSET, out);
  bool ok = valid();
  if (!ok) {
    store.get(0, out);  // saved by 1.3.0 or 1.3.1
    ok = valid();
  }
  store.end();
  return ok;
#endif
}

bool NexHubIoT::_storeSettings(const SavedSettings& in) {
#if defined(ESP32)
  SavedSettings copy = in;
#else
  SavedSettings copy{};
  EEPROMClass store;
  store.begin(NEXHUB_IOT_EEPROM_SECTOR);
  // Remove the copy an older version left at the start, but only if it is ours.
  store.get(0, copy);
  if (copy.magic == NEXHUB_IOT_SETTINGS_MAGIC && copy.checksum == _settingsChecksum(copy)) {
    store.put(0, SavedSettings{});
  }
  copy = in;
#endif
  copy.magic = NEXHUB_IOT_SETTINGS_MAGIC;
  copy.ssid[sizeof(copy.ssid) - 1] = '\0';
  copy.pass[sizeof(copy.pass) - 1] = '\0';
  copy.token[sizeof(copy.token) - 1] = '\0';
  copy.checksum = _settingsChecksum(copy);
#if defined(ESP32)
  nvs_handle_t handle = 0;
  if (nvs_open("nexhub_iot", NVS_READWRITE, &handle) != ESP_OK) return false;
  esp_err_t err = nvs_set_blob(handle, "cfg", &copy, sizeof(copy));
  if (err == ESP_OK) err = nvs_commit(handle);
  nvs_close(handle);
  return err == ESP_OK;
#else
  store.put(NEXHUB_IOT_EEPROM_OFFSET, copy);
  bool ok = store.commit();
  store.end();
  return ok;
#endif
}

void NexHubIoT::forgetSettings() {
#if defined(ESP32)
  nvs_handle_t handle = 0;
  if (nvs_open("nexhub_iot", NVS_READWRITE, &handle) == ESP_OK) {
    nvs_erase_all(handle);
    nvs_commit(handle);
    nvs_close(handle);
  }
#else
  SavedSettings old;
  EEPROMClass store;
  store.begin(NEXHUB_IOT_EEPROM_SECTOR);
  store.get(0, old);  // a copy left by 1.3.0 or 1.3.1
  if (old.magic == NEXHUB_IOT_SETTINGS_MAGIC && old.checksum == _settingsChecksum(old)) {
    store.put(0, SavedSettings{});
  }
  store.put(NEXHUB_IOT_EEPROM_OFFSET, SavedSettings{});
  store.commit();
  store.end();
#endif
  _wifiSsid = "";
  _wifiPass = "";
  _useToken(_defaultToken);  // the saved token is gone from memory too
  _log("Saved Wi-Fi and token cleared");
}

void NexHubIoT::setSetupButton(int8_t pin, bool activeLow, uint32_t holdMs) {
  _setupPin = pin;
  _setupPinActiveLow = activeLow;
  _setupHoldMs = holdMs;
  _setupPressedMs = 0;
  if (_setupPin >= 0) pinMode(_setupPin, _setupPinActiveLow ? INPUT_PULLUP : INPUT);
}

bool NexHubIoT::_setupButtonDown() const {
  return _setupPin >= 0 && digitalRead(_setupPin) == (_setupPinActiveLow ? LOW : HIGH);
}

// Called from loop(): opens the setup page once the button has been held long enough.
void NexHubIoT::_checkSetupButton(uint32_t now) {
  if (_setupActive || !_setupButtonDown()) {
    _setupPressedMs = 0;
    return;
  }
  if (_setupPressedMs == 0) {
    _setupPressedMs = now ? now : 1;
  } else if ((now - _setupPressedMs) >= _setupHoldMs) {
    _setupPressedMs = 0;
    _log("Setup button held; opening setup page");
    startSetup();
  }
}

void NexHubIoT::setSetupFallback(uint32_t afterMs) {
  _setupFallbackMs = afterMs;
}

bool NexHubIoT::beginWithSetup(const char* apName, const char* apPassword, uint32_t connectTimeoutMs) {
  _apName = (apName && apName[0]) ? String(apName) : String("NexHub-Setup");
  _apPassword = apPassword ? String(apPassword) : String("");
  _setupConfigured = true;
  _setupPasswordWarned = false;

  // Also works at start-up for a button on an ordinary pin (not GPIO 0, see the header).
  if (_setupPin >= 0) delay(15);
  bool buttonHeld = _setupButtonDown();

  SavedSettings saved;
  bool hasSaved = _loadSettings(saved) && saved.ssid[0] != '\0';
  if (hasSaved) {
    _wifiSsid = saved.ssid;
    _wifiPass = saved.pass;
    if (saved.token[0] != '\0') {
      _useToken(saved.token);
    }
  }

  if (!hasSaved || _token.length() == 0) {
    _log("No saved Wi-Fi or device token; opening setup page");
    _openSetup(SetupMode::REQUIRED);
    return false;
  }

  if (buttonHeld) {
    _log("Setup button held at start-up; opening setup page");
    _openSetup(SetupMode::MANUAL);
    return false;
  }

  if (connectWiFi(_wifiSsid.c_str(), _wifiPass.c_str(), connectTimeoutMs)) {
    return true;
  }

  _log("Saved Wi-Fi unreachable; opening setup page");
  _openSetup(SetupMode::FALLBACK);
  return false;
}

void NexHubIoT::startSetup() {
  if (_apName.length() == 0) _apName = "NexHub-Setup";
  _openSetup(_wifiSsid.length() == 0 || _token.length() == 0 ? SetupMode::REQUIRED : SetupMode::MANUAL);
}

void NexHubIoT::_openSetup(SetupMode mode) {
  if (_setupActive) {
    if (_setupMode != SetupMode::REQUIRED) _setupMode = mode;
    return;
  }

  // WPA2 needs 8-63 characters. A wrong length is refused instead of opening an
  // unprotected network that anyone nearby could use to change Wi-Fi and token.
  if (_apPassword.length() > 0 && (_apPassword.length() < 8 || _apPassword.length() > 63)) {
    if (!_setupPasswordWarned) {
      _setupPasswordWarned = true;
      Serial.println("[NexHubIoT] Setup page NOT opened: the setup Wi-Fi password must be 8-63 characters.");
    }
    return;
  }
  if (_apPassword.length() == 0 && !_setupPasswordWarned) {
    _setupPasswordWarned = true;
    Serial.println("[NexHubIoT] WARNING: the setup Wi-Fi has no password; anyone nearby can change this board's Wi-Fi and token.");
  }

  // Scan nearby Wi-Fi networks before enabling AP (essential on RP2040).
  _scanOptions = "";
#if NEXHUB_IOT_PICO_RADIO
  _wifiScanning = false;
#endif
  WiFi.mode(WIFI_STA);
#if defined(ESP32) || defined(ESP8266)
  // Stop the chip's own reconnecting: it blocks the scan and keeps moving the
  // radio off the setup network's channel. loop() retries the saved Wi-Fi instead.
  // Leaving the network also keeps a page opened by startSetup() from closing at once.
  WiFi.setAutoReconnect(false);
  WiFi.disconnect();
  delay(100);
#endif
  int found = WiFi.scanNetworks();
  if (found > 0) {
    // Pick up to 15 unique SSIDs sorted by strongest signal.
    String seen[15];
    int32_t rssi[15];
    uint8_t count = 0;
    for (int i = 0; i < found; i++) {
      String name = WiFi.SSID(i);
      if (name.length() == 0) continue;
      int32_t sig = WiFi.RSSI(i);
      bool dup = false;
      for (uint8_t j = 0; j < count; j++) {
        if (seen[j] == name) {
          if (sig > rssi[j]) rssi[j] = sig;
          dup = true;
          break;
        }
      }
      if (!dup && count < 15) {
        seen[count] = name;
        rssi[count] = sig;
        count++;
      }
    }
    // Simple insertion sort by RSSI descending.
    for (uint8_t i = 1; i < count; i++) {
      String kn = seen[i];
      int32_t kr = rssi[i];
      int j = static_cast<int>(i) - 1;
      while (j >= 0 && rssi[j] < kr) {
        seen[j + 1] = seen[j];
        rssi[j + 1] = rssi[j];
        j--;
      }
      seen[j + 1] = kn;
      rssi[j + 1] = kr;
    }
    for (uint8_t i = 0; i < count; i++) {
      String esc = htmlEscape(seen[i]);
      _scanOptions += "<option value=\"" + esc + "\">" + esc + " (" + String(rssi[i]) + " dBm)</option>";
    }
  }
#if defined(ESP32) || defined(ESP8266)
  WiFi.scanDelete();
#endif

  const char* apPassPtr = _apPassword.length() > 0 ? _apPassword.c_str() : nullptr;

#if defined(ARDUINO_ARCH_RP2040)
  WiFi.mode(WIFI_AP);
#else
  WiFi.mode(WIFI_AP_STA);
#endif
  if (apPassPtr) {
    WiFi.softAP(_apName.c_str(), apPassPtr);
  } else {
    WiFi.softAP(_apName.c_str());
  }
  delay(100);

  IPAddress apIp = WiFi.softAPIP();
  _dns = new DNSServer();
  _dns->start(53, "*", apIp);

  _web = new NexHubIoTWebServer(80);
  _web->on("/", HTTP_GET, [this]() { _handleSetupPage(); });
  _web->on("/save", HTTP_POST, [this]() { _handleSetupSave(); });
  _web->onNotFound([this]() { _handleSetupRedirect(); });
  _web->begin();

  _setupActive = true;
  _setupMode = mode;
  _setupSaved = false;
  _setupSavedAtMs = 0;
  _setupStartedMs = millis();
  _setupActivityMs = _setupStartedMs;

  _log("Setup page open on Wi-Fi '" + _apName + "' at http://" + apIp.toString());
}

void NexHubIoT::_closeSetup() {
  if (!_setupActive) return;
  if (_web) {
    _web->stop();
    delete _web;
    _web = nullptr;
  }
  if (_dns) {
    _dns->stop();
    delete _dns;
    _dns = nullptr;
  }
  WiFi.softAPdisconnect(true);
  WiFi.mode(WIFI_STA);
#if defined(ESP32) || defined(ESP8266)
  WiFi.setAutoReconnect(true);
#endif
  _setupActive = false;
  _setupSaved = false;
  _setupSavedAtMs = 0;
  _setupError = "";
  _scanOptions = "";
  _log("Setup page closed");
}

void NexHubIoT::_setupLoop(uint32_t now) {
  // The saved Wi-Fi came back (ESP32/ESP8266 look for it in the background). Checked
  // before serving the page, so it is never reachable from that Wi-Fi.
  if (_setupMode == SetupMode::FALLBACK && !_setupSaved && isConnected()) {
    _log("Wi-Fi recovered; closing setup page");
    _closeSetup();
    return;
  }

  if (_dns) _dns->processNextRequest();
  if (_web) _web->handleClient();
  now = millis();  // serving a page and writing to flash take time

  if (_setupSaved) {
    // Give the phone time to receive the "Settings saved" page before its Wi-Fi goes away.
    if ((now - _setupSavedAtMs) >= NEXHUB_IOT_SAVE_FLUSH_MS) _finishSetup();
    return;
  }
  if (_setupMode == SetupMode::REQUIRED) return;

  uint32_t idle = _setupMode == SetupMode::FALLBACK ? NEXHUB_IOT_SETUP_FALLBACK_IDLE_MS : NEXHUB_IOT_SETUP_IDLE_MS;
  if (WiFi.softAPgetStationNum() > 0 && idle < NEXHUB_IOT_SETUP_IDLE_MS) idle = NEXHUB_IOT_SETUP_IDLE_MS;
  if ((now - _setupActivityMs) >= idle || (now - _setupStartedMs) >= NEXHUB_IOT_SETUP_MAX_MS) {
    _log("Setup page timed out; returning to Wi-Fi reconnect");
    _closeSetup();
    _wifiDisconnectedSinceMs = now ? now : 1;  // avoid immediate fallback reopen
    _lastWifiAttemptMs = 0;
#if !NEXHUB_IOT_PICO_RADIO
    if (_wifiSsid.length() > 0) _startWiFi();
#endif
  }
}

// After "Save & Connect": try the new settings, and bring the page back with an
// explanation when they do not work (a mistyped password, most of the time).
void NexHubIoT::_finishSetup() {
  _closeSetup();
  if (connectWiFi(_wifiSsid.c_str(), _wifiPass.c_str(), 20000)) {
    _retrySoon();
    return;
  }
  _log("Could not join the saved Wi-Fi; reopening setup page");
  _setupError = "The board could not connect to \"" + _wifiSsid +
                "\". Check the name, type the password again and make sure the Wi-Fi is on.";
  _openSetup(SetupMode::FALLBACK);
}

void NexHubIoT::_handleSetupPage() {
  if (!_web) return;
  _setupActivityMs = millis();
  String mac = macAddress();
  String host = htmlEscape(endpointHost(_endpoint));
  String curSsid = htmlEscape(_wifiSsid);
  bool hasToken = _token.length() > 0;
  bool hasPass = _wifiSsid.length() > 0 && _wifiPass.length() > 0;

  String html;
  html.reserve(2800 + _scanOptions.length());
  html += "<!DOCTYPE html><html lang=\"en\"><head><meta charset=\"utf-8\">";
  html += "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">";
  html += "<title>" + htmlEscape(_apName) + " Setup</title>";
  html += "<style>";
  html += "body{font-family:system-ui,-apple-system,sans-serif;background:#f1f5f9;color:#0f172a;margin:0;padding:16px}";
  html += ".card{max-width:420px;margin:12px auto;background:#fff;border-radius:14px;padding:20px;box-shadow:0 4px 16px rgba(15,23,42,.08)}";
  html += "h1{font-size:18px;margin:0 0 4px}p.sub{font-size:13px;color:#475569;margin:0 0 16px}";
  html += "label{display:block;font-size:13px;font-weight:600;margin:12px 0 4px}";
  html += "input,select{width:100%;box-sizing:border-box;padding:10px 12px;border:1px solid #cbd5e1;border-radius:8px;font-size:14px}";
  html += "button{width:100%;margin-top:18px;padding:12px;border:0;border-radius:10px;background:#0284c7;color:#fff;font-size:15px;font-weight:700;cursor:pointer}";
  html += ".meta{margin-top:14px;padding-top:12px;border-top:1px solid #e2e8f0;font-size:12px;color:#64748b}";
  html += ".hint{font-size:12px;color:#64748b;margin-top:3px}";
  html += ".err{font-size:13px;color:#991b1b;background:#fee2e2;border-radius:8px;padding:10px 12px;margin:0 0 12px}";
  html += "</style></head><body><div class=\"card\">";
  html += "<h1>" + htmlEscape(_apName) + "</h1>";
  html += "<p class=\"sub\">Connect this board to Wi-Fi and " + host + ".</p>";
  if (_setupError.length() > 0) html += "<p class=\"err\" role=\"alert\">" + htmlEscape(_setupError) + "</p>";
  html += "<form method=\"POST\" action=\"/save\">";

  if (_scanOptions.length() > 0) {
    html += "<label for=\"pick\">Nearby Wi-Fi</label>";
    html += "<select id=\"pick\" name=\"pick\" onchange=\"if(this.value)document.getElementById('ssid').value=this.value\">";
    html += "<option value=\"\">-- Choose a network --</option>" + _scanOptions + "</select>";
  }

  html += "<label for=\"ssid\">Wi-Fi name (SSID)</label>";
  html += "<input id=\"ssid\" name=\"ssid\" maxlength=\"32\" required value=\"" + curSsid + "\" placeholder=\"Wi-Fi network name\">";

  html += "<label for=\"pass\">Wi-Fi password</label>";
  html += "<input id=\"pass\" name=\"pass\" type=\"password\" maxlength=\"64\" placeholder=\"";
  html += hasPass ? "Leave blank to keep the current password" : "Leave blank for open Wi-Fi";
  html += "\">";
  if (hasPass) {
    html += "<div class=\"hint\">Blank keeps the saved password for <b>" + curSsid + "</b>.</div>";
    html += "<label style=\"font-weight:400\"><input type=\"checkbox\" name=\"open\" value=\"1\" style=\"width:auto\"> This network has no password</label>";
  }

  html += "<label for=\"token\">Device token</label>";
  html += "<input id=\"token\" name=\"token\" maxlength=\"96\"";
  if (!hasToken) html += " required";
  html += " placeholder=\"" + String(hasToken ? "Leave blank to keep current token" : "rh_iot_... or nxh_dev_...") + "\">";
  if (hasToken) {
    html += "<div class=\"hint\">A token is already stored. Leave blank if you are only changing Wi-Fi.</div>";
  }

  html += "<button type=\"submit\">Save &amp; Connect</button></form>";
  html += "<div class=\"meta\">Server: <code>" + host + "</code>";
  if (mac.length() > 0) html += "<br>MAC: <code>" + htmlEscape(mac) + "</code>";
  html += "<br>Firmware: <code>" + htmlEscape(_fwVersion) + "</code></div>";
  html += "</div></body></html>";

  _web->send(200, "text/html; charset=utf-8", html);
}

void NexHubIoT::_handleSetupSave() {
  if (!_web) return;
  _setupActivityMs = millis();
  String ssid = _web->arg("ssid");
  if (ssid.length() == 0) ssid = _web->arg("pick");
  ssid.trim();
  String pass = _web->arg("pass");
  String token = _web->arg("token");
  token.trim();

  if (token.length() == 0 && _token.length() > 0) {
    token = _token;
  }
  // Same network and no new password typed: keep the saved one, so changing only
  // the token does not wipe the Wi-Fi password (unless "no password" is ticked).
  if (pass.length() == 0 && ssid == _wifiSsid && _wifiPass.length() > 0 && _web->arg("open") != "1") {
    pass = _wifiPass;
  }

  if (ssid.length() == 0 || ssid.length() > 32) {
    _web->send(400, "text/plain", "Please enter a Wi-Fi name (1-32 characters).");
    return;
  }
  if (pass.length() > 0 && pass.length() < 8) {
    _web->send(400, "text/plain", "The Wi-Fi password is too short: it has at least 8 characters. Go back and type it again.");
    return;
  }
  if (pass.length() > 64) {
    _web->send(400, "text/plain", "Wi-Fi password is too long (max 64 characters).");
    return;
  }
  if (token.length() == 0 || token.length() > 96) {
    _web->send(400, "text/plain", "Please enter a valid device token (1-96 characters).");
    return;
  }

  SavedSettings s{};
  strncpy(s.ssid, ssid.c_str(), sizeof(s.ssid) - 1);
  strncpy(s.pass, pass.c_str(), sizeof(s.pass) - 1);
  strncpy(s.token, token.c_str(), sizeof(s.token) - 1);

  if (!_storeSettings(s)) {
    _web->send(500, "text/plain", "Failed to save settings to flash.");
    return;
  }

  _wifiSsid = ssid;
  _wifiPass = pass;
  _useToken(token);
  _setupSaved = true;
  _setupSavedAtMs = millis();

  String html = "<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                "<meta name=\"viewport\" content=\"width=device-width,initial-scale=1\">"
                "<title>Saved</title>"
                "<style>body{font-family:system-ui,sans-serif;background:#f1f5f9;padding:24px;text-align:center}"
                ".box{max-width:380px;margin:24px auto;background:#fff;border-radius:14px;padding:24px;box-shadow:0 4px 16px rgba(15,23,42,.08)}</style>"
                "</head><body><div class=\"box\"><h2>Settings saved</h2><p>Connecting to <strong>" +
                htmlEscape(ssid) +
                "</strong>&hellip;</p><p style=\"color:#64748b;font-size:13px\">You can now close this page and return to your normal Wi-Fi. If the board cannot connect, its setup Wi-Fi comes back within a minute.</p></div></body></html>";
  _web->send(200, "text/html; charset=utf-8", html);
  _log("Setup settings saved for Wi-Fi '" + ssid + "'");
}

void NexHubIoT::_handleSetupRedirect() {
  if (!_web) return;
  String target = "http://" + WiFi.softAPIP().toString() + "/";
  _web->sendHeader("Location", target, true);
  _web->send(302, "text/plain", "");
}

#endif // NEXHUB_IOT_HAS_SETUP
