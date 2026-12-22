// Runs the real library source against a simulated router, server, broker and phone.
// Built once per board by run.sh. Every scenario is a fault seen in 1.3.0 or 1.3.1,
// or behaviour promised in README.md / PROTOCOL.md.
#include <algorithm>
#if defined(ESP32) || defined(ARDUINO_ARCH_RP2040)
#include <PubSubClient.h>
#endif
#include "NexHubIoT.h"

#if defined(ESP32)
#include <nvs.h>
static const char* BOARD = "ESP32";
#elif defined(ESP8266)
#include <EEPROM.h>
static const char* BOARD = "ESP8266";
#elif defined(ARDUINO_ARCH_RP2040)
#include <EEPROM.h>
#include <pico/cyw43_arch.h>
static const char* BOARD = "Pico W";
#else
static const char* BOARD = "UNO R4";
#endif

uint32_t g_ms = 1000;
long long g_time = -1;
std::map<int, int> g_pins;
SerialT Serial;
World W;
WiFiT WiFi;
#if defined(ESP32)
std::string g_nvs;
#elif !defined(ARDUINO_UNOR4_WIFI)
uint8_t g_flash[4096];
EEPROMClass EEPROM;
#endif
#if defined(ARDUINO_ARCH_RP2040)
cyw43_t cyw43_state;
#endif
#if defined(ARDUINO_UNOR4_WIFI)
bool g_closeFast = false;
std::string g_host;
int g_port = 0;
#else
NTPT NTP;
#endif
#if NEXHUB_IOT_HAS_PUSH
PubSubClient* g_mqtt;
#endif

static int failed = 0;
static void check(bool ok, const char* what, const std::string& got = "") {
  printf("  %s %s%s%s\n", ok ? "ok  " : "FAIL", what, got.empty() ? "" : "  -> ", got.c_str());
  failed += !ok;
}
static std::string num(long v, const char* unit = "") { return std::to_string(v) + unit; }

static std::string okReply(const std::string& more) {
  return "{\"success\":true,\"data\":{\"server_time\":1800000000," + more + "}}";
}
static const char* PLAIN = "\"next_sync_ms\":30000,\"features\":[\"events\",\"history\"],\"max_body\":16384";
#if NEXHUB_IOT_HAS_PUSH
static const char* PUSH =
  "\"next_sync_ms\":15000,\"features\":[\"push\"],\"push\":{\"mqtt\":{\"host\":\"mqtt.example\",\"port\":8883,"
  "\"username\":\"u\",\"topic\":\"t\",\"status_topic\":\"s\"}}";
#endif
static const char* GATE = "{\"id\":\"c1\",\"channel\":\"gate\",\"value\":true,\"mode\":\"trigger\"}";

static void reset(bool clockSet = true) {
  g_ms += 100000;
  W = World();
  W.server = [](const std::string&, const std::string&) { return Reply(200, okReply(PLAIN)); };
  g_time = clockSet ? 1800000000 : -1;
  g_pins.clear();
  Serial.out.clear();
#if defined(ESP32)
  g_nvs.clear();
#elif !defined(ARDUINO_UNOR4_WIFI)
  memset(g_flash, 0xFF, sizeof g_flash);
#endif
}

// Runs loop() like a sketch does; returns how long the sketch was held up in total.
static uint32_t worst;
template <class Each>
static uint32_t run(NexHubIoT& hub, uint32_t ms, Each each) {
  uint32_t start = g_ms, held = 0;
  worst = 0;
  while (g_ms - start < ms) {
    uint32_t before = g_ms;
    hub.loop();
    uint32_t took = g_ms - before;
    held += took;
    if (took > worst) worst = took;
    each();
    g_ms += 20;
  }
  return held;
}
static uint32_t run(NexHubIoT& hub, uint32_t ms) { return run(hub, ms, [] {}); }
static bool sent(const char* text) {
  for (auto& b : W.bodies) if (b.find(text) != std::string::npos) return true;
  return false;
}

static void wifi() {
  printf("Wi-Fi\n");
  {
    reset();
    W.routerOpen = true;
    NexHubIoT hub("t");
    check(hub.connectWiFi("KosHotspot", ""), "joins a network without a password");
  }
  {
    reset();
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 5000);
    W.routerUp = false;
    uint32_t held = run(hub, 600000);
    check(!hub.isConnected(), "notices that the router is gone");
    check(held < 600000 / 20, "sketch keeps running while Wi-Fi is down (held up < 5%)", num(held / 6000, "%"));
    W.routerUp = true;
    size_t before = W.bodies.size();
    run(hub, 60000);
    check(hub.isConnected() && W.bodies.size() > before, "reconnects and syncs within 60 s of the router coming back");
  }
  {
    reset();
    W.routerHidden = true;
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    W.routerUp = false;
    run(hub, 120000);
    W.routerUp = true;
    run(hub, 300000);
    check(hub.isConnected(), "finds a hidden network again");
  }
  {
    reset();
    W.pass = "another-one";
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    uint32_t held = run(hub, 1800000);
    check(held < 1800000 / 10, "wrong password: sketch held up < 10%", num(held / 18000, "%"));
  }
}

static void clockAndServer() {
  printf("Clock, server and rate limit\n");
#if !defined(ARDUINO_UNOR4_WIFI)
  {
    reset(false);
    W.ntpWorks = false;
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    uint32_t held = run(hub, 600000);
    check(held == 0, "a network that blocks NTP does not hold up the sketch", num(worst, " ms"));
    check(hub.lastError().startsWith("Waiting for network time"), "and lastError() says why nothing is sent");
    W.ntpWorks = true;
    run(hub, 70000);
    check(!W.bodies.empty(), "starts syncing once the clock can be set");
  }
  {
    reset(false);
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    check(hub.syncNow(), "syncNow() straight after start-up sets the clock and syncs");
  }
#endif
  {
    // RoomHub: 20 syncs a minute, 6 at once.
    reset();
    double tokens = 6;
    uint32_t last = g_ms, lastOk = 0, silence = 0;
    int refused = 0;
    W.server = [&](const std::string&, const std::string&) {
      tokens = std::min(6.0, tokens + (g_ms - last) / 3000.0);
      last = g_ms;
      if (tokens < 1) {
        refused++;
        return Reply(429, "{\"success\":false,\"error\":\"Too fast\",\"retry_after_ms\":" + std::to_string((int)((1 - tokens) * 3000) + 1) + "}");
      }
      tokens -= 1;
      if (lastOk) silence = std::max(silence, g_ms - lastOk);
      lastOk = g_ms;
      return Reply(200, okReply(PLAIN));
    };
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 3000);
    float ppm = 300;
    run(hub, 600000, [&] { hub.event("smoke_ppm", ppm += 1.0f); });
    check(refused == 0, "event() on every loop(): never refused by the server", num(refused, " refused"));
    check(silence <= 8000, "and never quiet for more than 8 s", num(silence, " ms"));
  }
  {
    reset();
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 10000);
    W.server = [](const std::string&, const std::string&) { return Reply(503, ""); };
    hub.event("smoke", true);
    run(hub, 2500);
    W.server = [](const std::string&, const std::string&) { return Reply(200, okReply(PLAIN)); };
    W.bodies.clear();
    run(hub, 8000);
    check(sent("\"reason\":\"event\""), "an alarm that failed once is sent again within 8 s");
  }
  {
    reset();
    W.server = [](const std::string&, const std::string&) { return Reply(429, "{\"error\":\"Slow down\",\"retry_after_ms\":45000}"); };
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 500);
    size_t n = W.bodies.size();
    hub.event("smoke", true);
    run(hub, 40000);
    check(n == 1 && W.bodies.size() == n, "retry_after_ms is honoured, also by event()");
    check(hub.lastError() == "HTTP 429: Slow down", "and the server's message is in lastError()");
  }
  {
    reset();
    W.server = [](const std::string&, const std::string&) { return Reply(503, ""); };
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 600000);
    W.bodies.clear();
    run(hub, 1800000);
    check(W.bodies.size() >= 25 && W.bodies.size() <= 31, "server down: one attempt a minute", num(W.bodies.size(), " in 30 min"));
  }
  {
    reset();
    W.server = [](const std::string&, const std::string&) { return Reply(200, okReply("\"next_sync_ms\":600000")); };
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 2000);
    W.server = [](const std::string&, const std::string&) { return Reply(503, ""); };
    run(hub, 600000);
    W.bodies.clear();
    run(hub, 1800000);
    check(W.bodies.size() <= 4, "a slowed-down board does not speed up during an outage", num(W.bodies.size(), " in 30 min"));
  }
}

static void history() {
  printf("Offline history\n");
  {
    reset();
#if defined(ARDUINO_UNOR4_WIFI)
    g_time = -1;  // no NTP clock: uses the server's
#endif
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    hub.set("temp", 20.0f);
    run(hub, 40000);
    W.routerUp = false;
    run(hub, 250000);
    check(hub.historyCount() >= 3, "keeps readings while offline", num(hub.historyCount()));
    W.routerUp = true;
    run(hub, 60000);
    check(hub.historyCount() == 0 && sent("\"history\""), "and uploads them afterwards");
  }
  {
    reset();
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    W.server = [](const std::string&, const std::string&) { return Reply(200, okReply("\"next_sync_ms\":5000,\"features\":[\"history\"],\"max_body\":1024")); };
    char key[48];
    for (int i = 0; i < 16; i++) { snprintf(key, sizeof key, "key_%02d_abcdefghijklmnopqrstuvwxyz", i); hub.set(key, 1.5f); }
    run(hub, 6000);
    W.routerUp = false;
    run(hub, 130000);
    W.routerUp = true;
    run(hub, 60000);
    W.bodies.clear();
    run(hub, 60000);
    check(W.bodies.size() <= 13, "a reading that never fits does not cause a sync storm", num(W.bodies.size(), " in 60 s"));
  }
}

static void commands() {
  printf("Commands\n");
  auto withCommand = [](bool* pending, const char* base) {
    return [pending, base](const std::string&, const std::string&) {
      std::string more = base;
      if (*pending) { more += std::string(",\"commands\":[") + GATE + "]"; *pending = false; }
      return Reply(200, okReply(more));
    };
  };
#if NEXHUB_IOT_HAS_PUSH
  {
    reset();
    bool pending = false;
    W.server = withCommand(&pending, PUSH);
    NexHubIoT hub("t");
    int ran = 0;
    hub.onTrigger("gate", [&] { if (++ran < 20) hub.syncNow(); });
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 5000);
    pending = true;
    g_mqtt->pushed = std::string("{\"commands\":[") + GATE + "]}";
    run(hub, 20000);
    check(ran == 1, "pushed gate command runs once, even when its callback calls syncNow()", num(ran, " time(s)"));
    check(sent("\"acks\":[{\"id\":\"c1\",\"ok\":true}]"), "and is confirmed to the server");
  }
  {
    reset();
    W.server = [](const std::string&, const std::string&) { return Reply(200, okReply(PUSH)); };
    W.mqttPortBlocked = true;
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    uint32_t held = run(hub, 600000);
    check(held < 60000, "a network that blocks the MQTT port holds up the sketch < 10%", num(held / 6000, "%"));
    W.bodies.clear();
    held = run(hub, 3600000);
    check(held - W.bodies.size() * W.httpMs < 36000, "and < 1% in the long run", num((held - W.bodies.size() * W.httpMs) / 1000, " s per hour"));
  }
  {
    reset();
    W.server = [](const std::string&, const std::string&) { return Reply(200, okReply(PUSH)); };
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 70000);
    W.requestAt.clear();
    g_mqtt->up = false;
    uint32_t dropped = g_ms;
    run(hub, 10000);
    check(hub.pushConnected() && !W.requestAt.empty() && W.requestAt[0] - dropped < 4000, "after a lost push connection, missed commands are fetched at once");
  }
#endif
  {
    reset();
    bool pending = true;
    W.server = withCommand(&pending, PLAIN);
    NexHubIoT hub("t");
    int ran = 0;
    hub.onTrigger("gate", [&] { ran++; for (int i = 0; i < 3; i++) hub.loop(); });
    hub.connectWiFi("Kos Wifi", "rightpass1");
#if defined(ARDUINO_UNOR4_WIFI)
    g_closeFast = true;
#endif
    run(hub, 3000);
#if defined(ARDUINO_UNOR4_WIFI)
    g_closeFast = false;
#endif
    check(ran == 1 && W.bodies.size() == 2 && sent("\"acks\""), "polled command runs once and is confirmed within 3 s");
  }
  {
    reset();
    bool pending = true;
    W.server = [&pending](const std::string&, const std::string&) {
      std::string more = std::string(PLAIN) + ",\"desired\":{\"valve\":true}";
      if (pending) more += ",\"commands\":[{\"id\":\"p1\",\"channel\":\"pump\",\"value\":true}]";
      pending = false;
      return Reply(200, okReply(more));
    };
    NexHubIoT hub("t");
    hub.onToggle("pump", [&](bool) { hub.set("pump", false); });  // tank is full: refuse
    hub.onToggle("valve", [&](bool) { hub.set("valve", false); });
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 3000);
    check(W.bodies.back().find("\"pump\":false") != std::string::npos && W.bodies.back().find("\"valve\":false") != std::string::npos,
          "a callback that refuses a command can report the real value");
  }
  {
    reset();
    W.server = [](const std::string&, const std::string&) {
      std::string list;
      for (int i = 0; i < 20; i++) list += (i ? "," : "") + std::string("{\"id\":\"c") + std::to_string(i) + "\",\"channel\":\"gate\",\"value\":true}";
      return Reply(200, okReply(std::string(PLAIN) + ",\"commands\":[" + list + "]"));  // sent again every time
    };
    NexHubIoT hub("t");
    int ran = 0;
    hub.onTrigger("gate", [&] { ran++; });
    hub.connectWiFi("Kos Wifi", "rightpass1");
    run(hub, 5000);
    check(ran == 20, "20 commands sent again and again run once each", num(ran));
    check(sent("\"c19\""), "and all 20 are confirmed");
  }
}

static void values() {
  printf("Values\n");
  {
    reset();
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
#if !defined(LIBRARY_131)
    enum Mode { AUTO = 2 };
    hub.set("u32", (uint32_t)4000000000UL);
    hub.set("ulong", millis() / 1000);
    hub.set("mode", AUTO);
    hub.set("flash", F("text"));
    hub.sendEvery(10000, "light", analogRead(34));
    hub.sendEvery(10000, "volt", analogRead(34) * 3.3 / 4095);
    hub.event("people", 3);
    hub.event("ppm", 250.5);
    hub.event("door", String("open"));
    run(hub, 500);
    const std::string& b = W.bodies.back();
    check((b.find("\"u32\":4000000000") != std::string::npos || b.find("\"u32\":4e9") != std::string::npos) && b.find("\"mode\":2") != std::string::npos &&
          b.find("\"flash\":\"text\"") != std::string::npos && b.find("\"light\":1234") != std::string::npos &&
          b.find("\"people\":3") != std::string::npos && b.find("\"ppm\":250.5") != std::string::npos &&
          b.find("\"door\":\"open\"") != std::string::npos, "every number and text type can be sent", b.substr(b.find("\"state\""), 170));
#endif
  }
  {
    reset();
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    hub.set("temp", NAN);
    hub.set("on", true);
    hub.set("noise", "ab\xFF\xC3(");
    std::string longText;
    for (int i = 0; i < 200; i++) longText += "\xC3\xA9";  // é
    hub.set("long", longText.c_str());
    run(hub, 500);
    const std::string& b = W.bodies.back();
    check(b.find("\"temp\":null") != std::string::npos && b.find("\"on\":true") != std::string::npos, "NAN is sent as 'no reading'");
    check(b.find("\"noise\":\"ab?\?(\"") != std::string::npos, "bytes that are not text are replaced");
    size_t from = b.find("\"long\":\"") + 8;
    check(b.find('"', from) - from == 320, "a long text is cut to 160 whole characters");
  }
  {
    reset();
    NexHubIoT hub("t");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    char key[8];
    for (int i = 0; i < 20; i++) { snprintf(key, sizeof key, "ch%d", i); hub.set(key, 1.0f); }
    check(Serial.out.find("ch16") != std::string::npos, "a 17th channel is reported on the serial monitor");
  }
}

#if NEXHUB_IOT_HAS_SETUP
static const char* AP_PASS = "change-this";
static void submit(const char* ssid, const char* pass, const char* token) {
  W.form = {{"ssid", ssid}, {"pass", pass}, {"token", token}};
}
// A board set up through the page earlier; the saved settings stay in flash.
static void installed(const char* token = "rh_iot_old") {
  NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
  hub.beginWithSetup("RoomHub-Sensor", AP_PASS);
  submit("Kos Wifi", "rightpass1", token);
  run(hub, 30000);
}
static uint32_t until(NexHubIoT& hub, uint32_t limit, std::function<bool()> done) {
  uint32_t start = g_ms;
  while (!done() && g_ms - start < limit) { hub.loop(); g_ms += 20; }
  return g_ms - start;
}

static void setupPage() {
  printf("Setup page\n");
  {
    reset();
    NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
    hub.beginWithSetup("RoomHub-Sensor", AP_PASS);
    run(hub, 700000);
    check(W.ap, "a new board keeps its page open until it is set up");
    submit("Kos Wifi", "rightpass1", "rh_iot_x");
    until(hub, 60000, [] { return !W.ap; });
    check(W.apClosedAt - W.pageSentAt >= 1500, "phone has time to receive 'Settings saved'", num(W.apClosedAt - W.pageSentAt, " ms"));
    run(hub, 10000);
    check(hub.isConnected() && !W.bodies.empty(), "then the board connects and syncs");
  }
  {
    reset();
    installed();
    W.routerUp = false;
    NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
    uint32_t start = g_ms;
    hub.beginWithSetup("RoomHub-Sensor", AP_PASS);
    run(hub, 5000);
    check(W.ap, "saved Wi-Fi unreachable: the page opens and stays open");
    until(hub, 60000 - (g_ms - start), [] { return false; });
    W.routerUp = true;
    until(hub, 3000000, [&] { return hub.isConnected(); });
    check(g_ms - start < 200000, "power cut, router needs 60 s: back online within 200 s", num((g_ms - start) / 1000, " s"));
    run(hub, 2000);
    check(!W.ap, "and the page is closed again");
  }
  {
    reset();
    installed();
    NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
    hub.beginWithSetup("RoomHub-Sensor", AP_PASS);
    run(hub, 5000);
    W.pass = "newpassword";
    W.routerUp = false;
    run(hub, 1000);
    W.routerUp = true;
    until(hub, 3000000, [] { return W.ap; });
    submit("Kos Wifi", "typo-password", "");
    uint32_t opened = W.apOpened, start = g_ms;
    until(hub, 3000000, [&] { return W.apOpened > opened; });
    check(g_ms - start < 60000, "mistyped password: the page is back within a minute", num((g_ms - start) / 1000, " s"));
    W.openPage = true;
    run(hub, 100);
    check(W.page.find("could not connect to") != std::string::npos, "and explains what went wrong");
    submit("Kos Wifi", "short", "");
    run(hub, 100);
    check(W.pageStatus == 400 && W.ap, "a password under 8 characters is refused straight away");
    submit("Kos Wifi", "newpassword", "");
    until(hub, 60000, [&] { return hub.isConnected(); });
    check(hub.isConnected(), "the right password then works, with the token kept");
  }
  {
    reset();
    installed();
    NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
#if !defined(LIBRARY_131)
    hub.setSetupButton(0, true, 3000);
#else
    hub.setSetupButton(0, true);
#endif
    hub.beginWithSetup("RoomHub-Sensor", AP_PASS);
    run(hub, 5000);
    g_pins[0] = LOW;
    run(hub, 1000);
    g_pins[0] = HIGH;
    run(hub, 5000);
    check(!W.ap, "a short press of the setup button does nothing");
    g_pins[0] = LOW;
    run(hub, 4000);
    g_pins[0] = HIGH;
    check(W.ap, "holding it for 3 s while running opens the page");
    run(hub, 120000);
    check(W.ap, "the page is still there two minutes later");
    until(hub, 600000, [&] { return hub.isConnected(); });
    check(hub.isConnected() && !W.ap, "unused, it closes and the board goes back online");
  }
  {
    reset();
    installed("rh_iot_old");
    NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
    hub.beginWithSetup("RoomHub-Sensor", AP_PASS);
    hub.set("temp", 20.0f);
    int restored = 0;
    hub.onToggle("pump", [&](bool) { restored++; });
    W.server = [](const std::string&, const std::string&) { return Reply(503, ""); };
    run(hub, 200000);
    check(hub.historyCount() > 0, "(readings are waiting for the old device)", num(hub.historyCount()));
    hub.startSetup();
    submit("Kos Wifi", "rightpass1", "rh_iot_new");
    W.server = [](const std::string&, const std::string&) { return Reply(200, okReply(std::string(PLAIN) + ",\"desired\":{\"pump\":true}")); };
    W.bodies.clear();
    until(hub, 60000, [] { return !W.bodies.empty(); });
    run(hub, 120000);
    check(!W.bodies.empty() && !sent("\"history\""), "after a new token, the old device's readings are not sent for the new one");
    check(restored == 1, "and the new device's switches are restored");
  }
#if !defined(ESP32)
  {
    reset();
    EEPROM.begin(512);
    for (int i = 0; i < 512; i++) EEPROM.write(i, 0x5A);
    EEPROM.commit();
    installed();
    int kept = 0;
    EEPROM.begin(4096);
    for (int i = 0; i < 512; i++) kept += EEPROM.read(i) == 0x5A;
    check(kept == 512, "saving the settings keeps the sketch's own EEPROM data", num(kept, " of 512 bytes"));
  }
#if !defined(LIBRARY_131)
  {
    reset();
    installed();
    memmove(g_flash, g_flash + 3840, 256);  // where 1.3.0 and 1.3.1 kept them
    memset(g_flash + 3840, 0xFF, 256);
    NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
    check(hub.beginWithSetup("RoomHub-Sensor", AP_PASS), "settings saved by 1.3.1 still work after the update");
    hub.forgetSettings();
    NexHubIoT again("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
    check(!again.beginWithSetup("RoomHub-Sensor", AP_PASS), "and forgetSettings() removes them");
  }
#endif
#endif
  {
    reset();
    NexHubIoT hub("", NEXHUB_IOT_ROOMHUB_ENDPOINT);
    hub.beginWithSetup("RoomHub-Sensor", "short");
    run(hub, 1000);
    check(!W.ap, "no unprotected network when the setup password is too short");
  }
}
#endif

int main() {
  printf("== %s, NexHubIoT %s\n", BOARD, NEXHUB_IOT_VERSION);
  wifi();
  clockAndServer();
  history();
  commands();
  values();
#if NEXHUB_IOT_HAS_SETUP
  setupPage();
#endif
#if defined(ARDUINO_UNOR4_WIFI)
  {
    reset();
    NexHubIoT hub("t", "https://iot.example.org:8443/custom");
    hub.connectWiFi("Kos Wifi", "rightpass1");
    hub.ping();
    check(g_host == "iot.example.org" && g_port == 8443, "ping() stays on the configured server and port");
  }
#endif
  printf("%s: %d failed\n\n", BOARD, failed);
  return failed != 0;
}
