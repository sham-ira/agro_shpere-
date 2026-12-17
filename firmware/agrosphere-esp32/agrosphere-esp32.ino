/*
  AgroSphere ESP32 bridge (ESP32-WROVER-E, Arduino core for ESP32, ArduinoJson 7)

  STM32 -> ESP32 (one JSON line every ~2 s, 115200 baud):
    {"soil":42,"temp":28.5,"hum":61,"lux":5400,"water":73,"pump":0,"fan":0,"light":1,"mist":0,"mode":"auto"}
    optional: "event":"low_water"   (logged to history right away)

  ESP32 -> STM32 (one JSON line each):
    {"cmd":"set","dev":"pump","on":1}
    {"cmd":"auto"}
    {"cfg":{"soilMin":35,"tempMax":30,"humMin":40,"humMax":80,"luxMin":1000,"luxMax":20000,"waterMin":20}}

  Wiring (GPIO16/17 are used by the WROVER's PSRAM, so they are NOT used here):
    STM32 PA9  (TX) -> ESP32 GPIO25 (RX)
    STM32 PA10 (RX) <- ESP32 GPIO26 (TX)
    GND common
*/
#include <WiFi.h>
#include <WiFiClientSecure.h>
#include <HTTPClient.h>
#include <ArduinoJson.h>

#include "secrets.h"   // copy secrets.example.h to secrets.h and fill it in (secrets.h is git-ignored)

#define STM_RX 25
#define STM_TX 26

const unsigned long LIVE_MS = 5000, LOG_MS = 300000, CMD_MS = 2000, CFG_MS = 15000;

JsonDocument latest;
bool haveData = false;
String rxLine, lastCfg, lastEvent;
unsigned long tLive = 0, tLog = 0, tCmd = 0, tCfg = 0, tWifi = 0;

// ---- Supabase REST helper ----
int sbCall(const char* method, const String& path, const String& body, String* out = nullptr, const char* prefer = nullptr) {
  WiFiClientSecure client;
  client.setInsecure();               // class demo: skips certificate check
  HTTPClient http;
  http.setTimeout(4000);
  if (!http.begin(client, String(SB_URL) + "/rest/v1/" + path)) return -1;
  http.addHeader("apikey", SB_KEY);
  // Legacy anon keys are JWTs (start with "eyJ") and go in Authorization too.
  // New sb_publishable_... keys are not JWTs, so they are sent in the apikey header only.
  if (String(SB_KEY).startsWith("eyJ")) http.addHeader("Authorization", String("Bearer ") + SB_KEY);
  http.addHeader("Content-Type", "application/json");
  if (prefer) http.addHeader("Prefer", prefer);
  int code = http.sendRequest(method, body);
  if (out && code > 0) *out = http.getString();
  http.end();
  return code;
}

// ---- UART from STM32 ----
void readStm() {
  while (Serial2.available()) {
    char c = Serial2.read();
    if (c == '\n') {
      JsonDocument d;
      if (!deserializeJson(d, rxLine)) { latest = d; haveData = true; }
      rxLine = "";
    } else if (c != '\r' && rxLine.length() < 400) rxLine += c;
  }
}

String statusBody(bool withId) {
  JsonDocument d;
  if (withId) d["id"] = 1;
  const char* nums[] = {"soil", "temp", "hum", "lux", "water"};
  for (auto k : nums) d[k] = latest[k].as<float>();
  const char* bools[] = {"pump", "fan", "light", "mist"};
  for (auto k : bools) d[k] = latest[k].as<bool>();
  d["mode"] = latest["mode"] | "auto";
  String s; serializeJson(d, s); return s;
}

// ---- Upload ----
void pushLive() {
  sbCall("POST", "live?on_conflict=id", statusBody(true), nullptr, "resolution=merge-duplicates,return=minimal");
}
void pushLog(const char* event) {
  JsonDocument d; deserializeJson(d, statusBody(false));
  if (event && event[0]) d["event"] = event;
  String s; serializeJson(d, s);
  sbCall("POST", "readings", s, nullptr, "return=minimal");
}

// ---- Commands from the dashboard ----
void pollCommands() {
  String out;
  int code = sbCall("GET", "commands?handled=eq.false&order=id.asc&limit=10", "", &out);
  if (code != 200) return;
  JsonDocument d;
  if (deserializeJson(d, out)) return;
  for (JsonObject c : d.as<JsonArray>()) {
    String dev = c["device"] | "";
    JsonDocument m;
    if (dev == "auto") m["cmd"] = "auto";
    else { m["cmd"] = "set"; m["dev"] = dev; m["on"] = c["state"].as<bool>() ? 1 : 0; }
    serializeJson(m, Serial2); Serial2.print('\n');
    sbCall("PATCH", String("commands?id=eq.") + c["id"].as<long>(), "{\"handled\":true}", nullptr, "return=minimal");
  }
}

// ---- Thresholds from the dashboard ----
void pollConfig() {
  String out;
  int code = sbCall("GET", "config?id=eq.1&select=data", "", &out);
  if (code != 200) return;
  JsonDocument d;
  if (deserializeJson(d, out) || d.as<JsonArray>().size() == 0) return;
  String cfg; serializeJson(d[0]["data"], cfg);
  if (cfg != lastCfg) {
    lastCfg = cfg;
    Serial2.print("{\"cfg\":" + cfg + "}\n");
  }
}

void setup() {
  Serial.begin(115200);
  Serial2.begin(115200, SERIAL_8N1, STM_RX, STM_TX);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASS);
}

void loop() {
  readStm();
  unsigned long now = millis();

  if (WiFi.status() != WL_CONNECTED) {            // offline: STM32 keeps running on its own
    if (now - tWifi > 10000) { tWifi = now; WiFi.reconnect(); }
    return;
  }
  if (haveData && now - tLive >= LIVE_MS) { tLive = now; pushLive(); }
  if (haveData && now - tLog >= LOG_MS)   { tLog = now; pushLog(nullptr); }
  if (haveData) {                                  // log immediately when the STM32 reports a new event
    String ev = latest["event"] | "";
    if (ev != lastEvent) { lastEvent = ev; if (ev.length()) pushLog(ev.c_str()); }
  }
  if (now - tCmd >= CMD_MS) { tCmd = now; pollCommands(); }
  if (now - tCfg >= CFG_MS) { tCfg = now; pollConfig(); }
}
