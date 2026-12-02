#pragma once
// ============================================================
//  Веб-сервер и REST API (работает в основном loop, без потоков)
// ============================================================
#include <WebServer.h>
#include <WiFi.h>
#include <esp_sntp.h>
#include "config.h"
#include "hardware.h"
#include "control.h"
#include "logger.h"
#include "web_ui.h"

static WebServer server(80);

static void applyTime() {
  setenv("TZ", cfg.tz.c_str(), 1);
  tzset();
  if (WiFi.status() == WL_CONNECTED) {
    sntp_set_time_sync_notification_cb([](struct timeval*) { ntpSynced = true; });
    configTzTime(cfg.tz.c_str(), cfg.ntp.c_str());
  }
}

static bool guard() {
  if (cfg.webPass.length() && !server.authenticate("admin", cfg.webPass.c_str())) {
    server.requestAuthentication();
    return false;
  }
  return true;
}

static void sendJson(const JsonDocument& d, int code = 200) {
  String s; serializeJson(d, s);
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", s);
}
static void sendOk(bool ok, const String& err = "") {
  JsonDocument d; d["ok"] = ok;
  if (!ok) d["error"] = err;
  sendJson(d, ok ? 200 : 400);
}
static String fmtTs(uint32_t ts) {
  if (!ts) return "—";
  time_t t = ts; struct tm tm; localtime_r(&t, &tm);
  char b[24]; strftime(b, sizeof b, "%d.%m %H:%M:%S", &tm);
  return String(b);
}

static void hIndex() { if (!guard()) return; server.send_P(200, "text/html; charset=utf-8", INDEX_HTML); }

static void hState() {
  if (!guard()) return;
  JsonDocument d;
  time_t now = time(nullptr); struct tm tm; localtime_r(&now, &tm);
  char b[24]; strftime(b, sizeof b, "%d.%m.%Y %H:%M:%S", &tm);
  d["tv"] = timeValid();
  d["approx"] = timeApprox;
  d["time"] = timeValid() ? String(b) : String("время не синхронизировано");
  d["up"] = millis() / 1000;
  d["heap"] = ESP.getFreeHeap();
  d["sd"] = sdOk;
  JsonObject w = d["wifi"].to<JsonObject>();
  w["sta"] = WiFi.status() == WL_CONNECTED;
  w["ssid"] = WiFi.SSID();
  w["ip"] = WiFi.localIP().toString();
  w["ap"] = apMode;
  w["apip"] = WiFi.softAPIP().toString();
  w["rssi"] = WiFi.RSSI();
  JsonArray ca = d["circuits"].to<JsonArray>();
  for (size_t i = 0; i < cfg.circuits.size() && i < cst.size(); i++) {
    const CircuitCfg& k = cfg.circuits[i];
    JsonObject o = ca.add<JsonObject>();
    o["name"] = k.name; o["en"] = k.en; o["mode"] = k.mode; o["target"] = k.target;
    if (cst[i].sensorOk) o["temp"] = round1(cst[i].temp); else o["temp"] = nullptr;
    o["on"] = cst[i].on; o["reason"] = cst[i].reason; o["frost"] = cst[i].frost;
  }
  JsonArray sa = d["sensors"].to<JsonArray>();
  for (size_t i = 0; i < cfg.sensors.size() && i < sst.size(); i++) {
    JsonObject o = sa.add<JsonObject>();
    o["name"] = cfg.sensors[i].name; o["pin"] = cfg.sensors[i].pin; o["ok"] = sst[i].ok;
    if (sst[i].ok) o["temp"] = round1(sst[i].temp); else o["temp"] = nullptr;
  }
  JsonArray ra = d["relays"].to<JsonArray>();
  for (size_t i = 0; i < cfg.relays.size() && i < relayOn.size(); i++) {
    JsonObject o = ra.add<JsonObject>();
    o["name"] = cfg.relays[i].name; o["pin"] = cfg.relays[i].pin; o["on"] = (bool)relayOn[i];
  }
  sendJson(d);
}

static void hCfgGet() {
  if (!guard()) return;
  JsonDocument d; configToJson(d, cfg, true); sendJson(d);
}

static void hCfgPost() {
  if (!guard()) return;
  if (!server.hasArg("plain")) { sendOk(false, "пустой запрос"); return; }
  JsonDocument d;
  if (deserializeJson(d, server.arg("plain"))) { sendOk(false, "неверный JSON"); return; }
  Config tmp = cfg;
  String e = configFromJson(d.as<JsonVariantConst>(), tmp);
  if (e.length()) { sendOk(false, e); return; }
  String before = hwSig(cfg);
  cfg = tmp;
  if (hwSig(cfg) != before) hwApply();
  ctlSync();
  applyTime();
  saveConfig();
  cfgDirty = false;
  logEvent("Настройки сохранены (веб)");
  sendOk(true);
}

// быстрые действия со страницы статуса: режим / целевая температура
static void hQuick() {
  if (!guard()) return;
  JsonDocument d;
  if (!server.hasArg("plain") || deserializeJson(d, server.arg("plain"))) { sendOk(false, "неверный JSON"); return; }
  int c = d["c"] | -1;
  if (c < 0 || c >= (int)cfg.circuits.size()) { sendOk(false, "нет такого контура"); return; }
  CircuitCfg& k = cfg.circuits[c];
  if (!d["mode"].isNull()) {
    int m = constrain((int)d["mode"], 0, 2);
    if (m != k.mode) {
      k.mode = m;
      const char* n[3] = {"Авто", "Всегда вкл", "Всегда выкл"};
      logEvent("Контур «" + k.name + "»: режим «" + n[m] + "» (веб)");
    }
  }
  if (!d["target"].isNull()) k.target = constrain((float)d["target"], 5.0f, 85.0f);
  markCfgDirty();
  sendOk(true);
}

// ручная установка времени с браузера (если нет интернета / NTP)
static void hTime() {
  if (!guard()) return;
  JsonDocument d;
  if (!server.hasArg("plain") || deserializeJson(d, server.arg("plain"))) { sendOk(false, "неверный JSON"); return; }
  uint32_t t = d["t"].as<uint32_t>();
  if (t < 1700000000UL) { sendOk(false, "неверное время"); return; }
  timeSet(t);
  logEvent("Время установлено вручную (с браузера)");
  sendOk(true);
}

static void hLog() {
  if (!guard()) return;
  JsonDocument d;
  JsonArray a = d["items"].to<JsonArray>();
  for (int i = (int)logBuf.size() - 1; i >= 0; i--) {
    JsonObject o = a.add<JsonObject>();
    o["t"] = fmtTs(logBuf[i].ts);
    o["e"] = logBuf[i].text;
  }
  sendJson(d);
}

static void hLogTxt() {
  if (!guard()) return;
  server.sendHeader("Content-Disposition", "attachment; filename=heating-log.txt");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/plain; charset=utf-8", "");
  for (const LogEntry& e : logBuf) server.sendContent(fmtTs(e.ts) + "  " + e.text + "\r\n");
  server.sendContent("");
}

static void hSd() {
  if (!guard()) return;
  JsonDocument d;
  d["ok"] = sdOk;
  if (sdOk) {
    d["total"] = (uint32_t)(SD.totalBytes() / 1048576ULL);
    d["used"]  = (uint32_t)(SD.usedBytes() / 1048576ULL);
    std::vector<String> names; std::vector<uint32_t> sizes;
    File dir = SD.open("/logs");
    if (dir) {
      for (File f = dir.openNextFile(); f; f = dir.openNextFile())
        if (!f.isDirectory()) { names.push_back(String(f.name())); sizes.push_back(f.size()); }
      dir.close();
    }
    // новые сверху, не больше 31 файла
    std::vector<int> idx(names.size());
    for (size_t i = 0; i < idx.size(); i++) idx[i] = i;
    std::sort(idx.begin(), idx.end(), [&](int a, int b) { return names[a] > names[b]; });
    JsonArray fa = d["files"].to<JsonArray>();
    for (size_t i = 0; i < idx.size() && i < 31; i++) {
      JsonObject o = fa.add<JsonObject>();
      o["n"] = names[idx[i]]; o["s"] = sizes[idx[i]];
    }
  }
  sendJson(d);
}

static void hSdGet() {
  if (!guard()) return;
  String n = server.arg("f");
  if (!sdOk || n.length() == 0 || n.indexOf('/') >= 0 || n.indexOf("..") >= 0) { server.send(404, "text/plain", "Not found"); return; }
  File f = SD.open("/logs/" + n, FILE_READ);
  if (!f) { server.send(404, "text/plain", "Not found"); return; }
  server.sendHeader("Content-Disposition", "attachment; filename=" + n);
  server.streamFile(f, "text/plain; charset=utf-8");
  f.close();
}

static void hScan() {
  if (!guard()) return;
  JsonDocument d;
  JsonArray a = d["found"].to<JsonArray>();
  hwScan(a);
  sendJson(d);
}

static void webBegin() {
  server.on("/", HTTP_GET, hIndex);
  server.on("/api/state", HTTP_GET, hState);
  server.on("/api/config", HTTP_GET, hCfgGet);
  server.on("/api/config", HTTP_POST, hCfgPost);
  server.on("/api/quick", HTTP_POST, hQuick);
  server.on("/api/time", HTTP_POST, hTime);
  server.on("/api/log", HTTP_GET, hLog);
  server.on("/log.txt", HTTP_GET, hLogTxt);
  server.on("/api/log/clear", HTTP_POST, []() { if (!guard()) return; logClear(); logEvent("Журнал очищен"); sendOk(true); });
  server.on("/api/sd", HTTP_GET, hSd);
  server.on("/sd/get", HTTP_GET, hSdGet);
  server.on("/api/scan", HTTP_GET, hScan);
  server.on("/api/reboot", HTTP_POST, []() {
    if (!guard()) return;
    sendOk(true);
    delay(300);
    if (cfgDirty) saveConfig();
    ESP.restart();
  });
  server.onNotFound([]() { server.send(404, "text/plain", "Not found"); });
  server.begin();
}

static void webLoop() { server.handleClient(); }
