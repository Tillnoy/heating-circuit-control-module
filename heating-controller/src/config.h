#pragma once
// ============================================================
//  Конфигурация: структуры, значения по умолчанию, JSON, файл
// ============================================================
#include <Arduino.h>
#include <ArduinoJson.h>
#include <LittleFS.h>
#include <vector>

// ---- Фиксированные пины (экран задан в platformio.ini) ----
#define PIN_ENC_A   32
#define PIN_ENC_B   33
#define PIN_ENC_SW  25

// ---- Лимиты ----
#define MAX_SENSORS    8
#define MAX_RELAYS     8
#define MAX_CIRCUITS   8
#define MAX_INTERVALS  4

#define CONFIG_FILE "/config.json"
#define AP_SSID     "Heating-Setup"
#define AP_PASS     "heating123"

// ---- Структуры конфигурации ----
struct SensorCfg {
  String  name;
  uint8_t pin  = 4;
  String  addr;          // 16 hex-символов ROM адреса DS18B20; пусто = по индексу на шине
  uint8_t idx  = 0;      // индекс на шине (если addr пусто)
  uint8_t pull = 0;      // 0 нет, 1 pull-up, 2 pull-down (внутренняя подтяжка пина)
};

struct RelayCfg {
  String  name;
  uint8_t pin       = 26;
  bool    activeLow = true;   // модуль включается низким уровнем (типично)
  bool    openDrain = true;   // "выкл" = пин отпущен (Hi-Z) — надёжно для 5В-модулей от 3.3В
  uint8_t pull      = 0;      // 0 нет, 1 pull-up, 2 pull-down
};

struct IntervalCfg {
  bool     en   = true;
  uint16_t on   = 360;    // минуты от полуночи
  uint16_t off  = 1320;
  uint8_t  days = 0x7F;   // битовая маска: бит0 = Пн ... бит6 = Вс
};

struct CircuitCfg {
  String  name;
  bool    en       = true;
  uint8_t mode     = 0;      // 0 авто, 1 всегда вкл, 2 всегда выкл
  int8_t  sensor   = -1;     // индекс датчика
  int8_t  relay    = -1;     // индекс реле
  float   target   = 22.0f;
  float   hyst     = 1.0f;   // полный гистерезис (±hyst/2)
  float   frost    = 5.0f;   // защита от замерзания, 0 = выкл
  uint8_t failsafe = 1;      // при отказе датчика: 1 насос вкл, 0 выкл
  bool     seasonEn   = false;
  uint16_t seasonFrom = 1001;   // MMDD
  uint16_t seasonTo   = 430;    // MMDD (может переходить через Новый год)
  std::vector<IntervalCfg> iv;
};

struct Config {
  String   tz = "<+03>-3";            // Минск
  String   ntp = "pool.ntp.org";
  String   host = "heating";
  String   webPass;                   // пусто = без пароля (логин admin)
  String   wifiSsid, wifiPass;
  uint16_t minSwitch = 60;            // мин. секунд между переключениями насоса (авто-режим)
  uint16_t sleepSec = 30;             // сон экрана через N секунд без действий (0 = не отключать)
  int8_t   blPin = -1;                // GPIO подсветки экрана (вывод LED), -1 = не управляется
  std::vector<SensorCfg>  sensors;
  std::vector<RelayCfg>   relays;
  std::vector<CircuitCfg> circuits;
};

static Config cfg;

// ---- Глобальные флаги ----
static bool     apMode = false;
static bool     cfgDirty = false;
static uint32_t cfgDirtyAt = 0;
static void markCfgDirty() { cfgDirty = true; cfgDirtyAt = millis(); }

// Пины, которые пользователь может назначать датчикам/реле (без занятых экраном/энкодером).
// Исключены загрузочные 0, 2, 12 и входные-только 34-39. 14 и 15 заняты SD-картой (SCK/MOSI), 2 — CS карты, 34 — MISO карты.
// Свободные: 4, 13, 19, 21, 22, 26, 27.
// Подсветка экрана дополнительно может висеть на GPIO 12 (загрузочный пин: безопасен, пока к нему подключён только вход LED экрана).
static bool pinAllowed(int p) {
  static const uint8_t ok[] = {4, 13, 19, 21, 22, 26, 27};
  for (uint8_t v : ok) if (v == p) return true;
  return false;
}

// ---- Утилиты строк ----
static String truncUtf8(const String& s, int maxChars) {
  int chars = 0; unsigned i = 0;
  for (; i < s.length(); i++) {
    if (((uint8_t)s[i] & 0xC0) != 0x80) { if (chars == maxChars) break; chars++; }
  }
  return s.substring(0, i);
}
static String cleanName(String s, const char* fallback) {
  s.trim(); s.replace("\n", " "); s.replace("\r", " "); s.replace("\t", " ");
  s = truncUtf8(s, 20);
  if (!s.length()) s = fallback;
  return s;
}
static String cleanAddr(String s) {
  String o; s.toUpperCase();
  for (unsigned i = 0; i < s.length(); i++) if (isxdigit((unsigned char)s[i])) o += s[i];
  return o.length() == 16 ? o : String("");
}
static uint16_t validMD(int v, uint16_t def) {
  int m = v / 100, d = v % 100;
  return (m >= 1 && m <= 12 && d >= 1 && d <= 31) ? v : def;
}

// ---- Значения по умолчанию: 3 датчика, 4 реле, 3 контура ----
static void setDefaults(Config& c) {
  c = Config();
  const uint8_t sp[3] = {4, 13, 19};
  const uint8_t rp[4] = {26, 27, 21, 22};
  for (int i = 0; i < 3; i++) {
    SensorCfg s; s.name = "Датчик " + String(i + 1); s.pin = sp[i]; c.sensors.push_back(s);
  }
  for (int i = 0; i < 4; i++) {
    RelayCfg r; r.name = "Насос " + String(i + 1); r.pin = rp[i]; c.relays.push_back(r);
  }
  for (int i = 0; i < 3; i++) {
    CircuitCfg k; k.name = "Контур " + String(i + 1); k.sensor = i; k.relay = i; c.circuits.push_back(k);
  }
}

// ---- Config -> JSON ----
static void configToJson(JsonDocument& d, const Config& c, bool forWeb) {
  d["tz"] = c.tz; d["ntp"] = c.ntp; d["host"] = c.host; d["minSwitch"] = c.minSwitch;
  d["sleep"] = c.sleepSec; d["blPin"] = c.blPin;
  d["webPass"] = forWeb ? String("") : c.webPass;
  d["webPassSet"] = c.webPass.length() > 0;
  JsonObject w = d["wifi"].to<JsonObject>();
  w["ssid"] = c.wifiSsid;
  w["pass"] = forWeb ? String("") : c.wifiPass;
  w["passSet"] = c.wifiPass.length() > 0;

  JsonArray sa = d["sensors"].to<JsonArray>();
  for (const SensorCfg& s : c.sensors) {
    JsonObject o = sa.add<JsonObject>();
    o["name"] = s.name; o["pin"] = s.pin; o["addr"] = s.addr; o["idx"] = s.idx; o["pull"] = s.pull;
  }
  JsonArray ra = d["relays"].to<JsonArray>();
  for (const RelayCfg& r : c.relays) {
    JsonObject o = ra.add<JsonObject>();
    o["name"] = r.name; o["pin"] = r.pin; o["activeLow"] = r.activeLow; o["od"] = r.openDrain; o["pull"] = r.pull;
  }
  JsonArray ca = d["circuits"].to<JsonArray>();
  for (const CircuitCfg& k : c.circuits) {
    JsonObject o = ca.add<JsonObject>();
    o["name"] = k.name; o["en"] = k.en; o["mode"] = k.mode; o["sensor"] = k.sensor; o["relay"] = k.relay;
    o["target"] = k.target; o["hyst"] = k.hyst; o["frost"] = k.frost; o["failsafe"] = k.failsafe;
    JsonObject se = o["season"].to<JsonObject>();
    se["en"] = k.seasonEn; se["from"] = k.seasonFrom; se["to"] = k.seasonTo;
    JsonArray ia = o["iv"].to<JsonArray>();
    for (const IntervalCfg& v : k.iv) {
      JsonObject io = ia.add<JsonObject>();
      io["en"] = v.en; io["on"] = v.on; io["off"] = v.off; io["days"] = v.days;
    }
  }
}

// ---- JSON -> Config (с проверкой). Возвращает текст ошибки или "" ----
// Поля, которых нет в JSON, остаются как были в c.
static String configFromJson(JsonVariantConst d, Config& c) {
  c.tz   = truncUtf8(String(d["tz"] | c.tz.c_str()), 40);
  if (!c.tz.length()) c.tz = "<+03>-3";
  c.ntp  = truncUtf8(String(d["ntp"] | c.ntp.c_str()), 40);
  if (!c.ntp.length()) c.ntp = "pool.ntp.org";
  String h = truncUtf8(String(d["host"] | c.host.c_str()), 24);
  h.trim(); h.replace(" ", "-");
  c.host = h.length() ? h : String("heating");
  c.minSwitch = constrain((int)(d["minSwitch"] | (int)c.minSwitch), 0, 3600);
  c.sleepSec = constrain((int)(d["sleep"] | (int)c.sleepSec), 0, 3600);

  String wp = String(d["webPass"] | "");
  if (wp == "-") c.webPass = ""; else if (wp.length()) c.webPass = truncUtf8(wp, 32);
  JsonVariantConst w = d["wifi"];
  c.wifiSsid = truncUtf8(String(w["ssid"] | c.wifiSsid.c_str()), 32);
  String wpass = String(w["pass"] | "");
  if (wpass == "-") c.wifiPass = ""; else if (wpass.length()) c.wifiPass = truncUtf8(wpass, 63);

  if (d["sensors"].is<JsonArrayConst>()) {
    c.sensors.clear();
    for (JsonObjectConst o : d["sensors"].as<JsonArrayConst>()) {
      if ((int)c.sensors.size() >= MAX_SENSORS) break;
      SensorCfg s;
      s.name = cleanName(String(o["name"] | ""), "Датчик");
      s.pin  = o["pin"] | 4;
      s.addr = cleanAddr(String(o["addr"] | ""));
      s.idx  = constrain((int)(o["idx"] | 0), 0, 15);
      s.pull = constrain((int)(o["pull"] | 0), 0, 2);
      if (!pinAllowed(s.pin)) return "Датчик '" + s.name + "': пин " + String(s.pin) + " недопустим";
      c.sensors.push_back(s);
    }
  }
  if (d["relays"].is<JsonArrayConst>()) {
    c.relays.clear();
    for (JsonObjectConst o : d["relays"].as<JsonArrayConst>()) {
      if ((int)c.relays.size() >= MAX_RELAYS) break;
      RelayCfg r;
      r.name = cleanName(String(o["name"] | ""), "Реле");
      r.pin = o["pin"] | 26;
      r.activeLow = o["activeLow"] | true;
      r.openDrain = o["od"] | true;
      r.pull = constrain((int)(o["pull"] | 0), 0, 2);
      if (!pinAllowed(r.pin)) return "Реле '" + r.name + "': пин " + String(r.pin) + " недопустим";
      c.relays.push_back(r);
    }
  }
  // конфликты пинов
  for (size_t i = 0; i < c.relays.size(); i++) {
    for (size_t j = i + 1; j < c.relays.size(); j++)
      if (c.relays[i].pin == c.relays[j].pin) return "Два реле на одном пине " + String(c.relays[i].pin);
    for (const SensorCfg& s : c.sensors)
      if (s.pin == c.relays[i].pin) return "Пин " + String(s.pin) + " занят и датчиком, и реле";
  }
  {   // пин подсветки экрана
    int bp = d["blPin"] | (int)c.blPin;
    if (bp < 0) c.blPin = -1;
    else {
      if (!pinAllowed(bp) && bp != 12) return "Подсветка: пин " + String(bp) + " недопустим";
      for (const SensorCfg& s : c.sensors) if (s.pin == bp) return "Пин подсветки " + String(bp) + " занят датчиком";
      for (const RelayCfg& r : c.relays) if (r.pin == bp) return "Пин подсветки " + String(bp) + " занят реле";
      c.blPin = bp;
    }
  }
  if (d["circuits"].is<JsonArrayConst>()) {
    c.circuits.clear();
    for (JsonObjectConst o : d["circuits"].as<JsonArrayConst>()) {
      if ((int)c.circuits.size() >= MAX_CIRCUITS) break;
      CircuitCfg k;
      k.name = cleanName(String(o["name"] | ""), "Контур");
      k.en   = o["en"] | true;
      k.mode = constrain((int)(o["mode"] | 0), 0, 2);
      int si = o["sensor"] | -1, ri = o["relay"] | -1;
      k.sensor = (si >= 0 && si < (int)c.sensors.size()) ? si : -1;
      k.relay  = (ri >= 0 && ri < (int)c.relays.size()) ? ri : -1;
      k.target = constrain((float)(o["target"] | 22.0f), 5.0f, 85.0f);
      k.hyst   = constrain((float)(o["hyst"] | 1.0f), 0.2f, 10.0f);
      k.frost  = constrain((float)(o["frost"] | 5.0f), 0.0f, 15.0f);
      k.failsafe = (int)(o["failsafe"] | 1) ? 1 : 0;
      JsonObjectConst se = o["season"];
      k.seasonEn   = se["en"] | false;
      k.seasonFrom = validMD(se["from"] | 1001, 1001);
      k.seasonTo   = validMD(se["to"] | 430, 430);
      if (o["iv"].is<JsonArrayConst>()) {
        for (JsonObjectConst v : o["iv"].as<JsonArrayConst>()) {
          if ((int)k.iv.size() >= MAX_INTERVALS) break;
          IntervalCfg iv;
          iv.en   = v["en"] | true;
          iv.on   = constrain((int)(v["on"] | 360), 0, 1439);
          iv.off  = constrain((int)(v["off"] | 1320), 0, 1439);
          iv.days = ((int)(v["days"] | 127)) & 0x7F;
          k.iv.push_back(iv);
        }
      }
      c.circuits.push_back(k);
    }
  }
  return "";
}

static bool loadConfig() {
  setDefaults(cfg);
  File f = LittleFS.open(CONFIG_FILE, "r");
  if (!f) return false;
  JsonDocument d;
  DeserializationError err = deserializeJson(d, f);
  f.close();
  if (err) { Serial.println("config.json: ошибка разбора"); return false; }
  Config tmp = cfg;
  String e = configFromJson(d.as<JsonVariantConst>(), tmp);
  if (e.length()) { Serial.println("config.json: " + e); return false; }
  cfg = tmp;
  return true;
}

static bool saveConfig() {
  File f = LittleFS.open(CONFIG_FILE, "w");
  if (!f) return false;
  JsonDocument d;
  configToJson(d, cfg, false);
  serializeJson(d, f);
  f.close();
  return true;
}
