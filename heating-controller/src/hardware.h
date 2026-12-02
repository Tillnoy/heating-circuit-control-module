#pragma once
// ============================================================
//  Железо: датчики DS18B20 (по линиям 1-Wire) и реле
//  Пины и подтяжки берутся из конфигурации и применяются в hwApply()
// ============================================================
#include "config.h"
#include <OneWire.h>
#include <DallasTemperature.h>
#include <driver/gpio.h>

struct Bus { uint8_t pin; OneWire* ow; DallasTemperature* dt; uint32_t lastScan; };

struct SensorState {
  float   temp = NAN;
  bool    ok = false;       // есть свежее валидное измерение
  uint8_t fails = 0;        // подряд неудачных чтений
  bool    hasAddr = false;
  uint8_t addr[8];
  int     bus = -1;
};

static std::vector<Bus>         buses;
static std::vector<SensorState> sst;
static std::vector<uint8_t>     relayOn;
static std::vector<uint8_t>     relayPinsUsed;
static bool     hwConv = false;
static uint32_t hwLastReq = 0;

static float round1(float v) { return roundf(v * 10.0f) / 10.0f; }

static void applyPull(uint8_t pin, uint8_t pull) {
  gpio_set_pull_mode((gpio_num_t)pin,
    pull == 1 ? GPIO_PULLUP_ONLY : (pull == 2 ? GPIO_PULLDOWN_ONLY : GPIO_FLOATING));
}

static bool parseAddr(const String& s, uint8_t* a) {
  if (s.length() != 16) return false;
  for (int i = 0; i < 8; i++) {
    char h[3] = { s[2 * i], s[2 * i + 1], 0 };
    a[i] = (uint8_t)strtoul(h, nullptr, 16);
  }
  return true;
}
static String addrToStr(const uint8_t* a) {
  char b[17];
  for (int i = 0; i < 8; i++) sprintf(b + 2 * i, "%02X", a[i]);
  return String(b);
}

// Сигнатура "железной" части конфига — чтобы пересобирать пины только при реальных изменениях
static String hwSig(const Config& c) {
  String s;
  for (const SensorCfg& x : c.sensors) s += "S" + String(x.pin) + x.addr + String(x.idx) + String(x.pull) + ";";
  for (const RelayCfg& r : c.relays)
    s += "R" + String(r.pin) + String(r.activeLow) + String(r.openDrain) + String(r.pull) + ";";
  return s;
}

// ---- Реле ----
static void relayDrive(size_t i, bool on) {
  const RelayCfg& r = cfg.relays[i];
  const uint8_t onLevel = r.activeLow ? LOW : HIGH;
  if (on) {
    digitalWrite(r.pin, onLevel);          // сначала защёлка, потом режим выхода — без глитчей
    pinMode(r.pin, OUTPUT);
  } else if (r.openDrain) {
    // "выкл" = пин отпущен (Hi-Z), подтяжка по настройке
    pinMode(r.pin, r.pull == 1 ? INPUT_PULLUP : (r.pull == 2 ? INPUT_PULLDOWN : INPUT));
  } else {
    digitalWrite(r.pin, onLevel == HIGH ? LOW : HIGH);
    pinMode(r.pin, OUTPUT);
  }
}

static void hwSetRelay(size_t i, bool on) {
  if (i >= relayOn.size() || i >= cfg.relays.size()) return;
  if (relayOn[i] == (uint8_t)on) return;
  relayOn[i] = on;
  relayDrive(i, on);
}

// ---- Применение конфигурации: все реле в OFF, заново строятся шины датчиков ----
static void hwApply() {
  for (uint8_t p : relayPinsUsed) { pinMode(p, INPUT); applyPull(p, 0); }
  relayPinsUsed.clear();
  relayOn.assign(cfg.relays.size(), 0);
  for (size_t i = 0; i < cfg.relays.size(); i++) {
    relayPinsUsed.push_back(cfg.relays[i].pin);
    relayDrive(i, false);
  }

  for (Bus& b : buses) { delete b.dt; delete b.ow; }
  buses.clear();
  sst.assign(cfg.sensors.size(), SensorState());
  for (size_t i = 0; i < cfg.sensors.size(); i++) {
    const SensorCfg& s = cfg.sensors[i];
    int bi = -1;
    for (size_t j = 0; j < buses.size(); j++) if (buses[j].pin == s.pin) { bi = j; break; }
    if (bi < 0) {
      Bus b;
      b.pin = s.pin;
      b.ow = new OneWire(s.pin);
      b.dt = new DallasTemperature(b.ow);
      b.dt->begin();
      b.dt->setWaitForConversion(false);   // не блокируем loop на 750 мс
      b.lastScan = millis();
      buses.push_back(b);
      bi = buses.size() - 1;
    }
    applyPull(s.pin, s.pull);              // подтяжка линии датчика (как в WLED для кнопок)
    sst[i].bus = bi;
    sst[i].hasAddr = parseAddr(s.addr, sst[i].addr);
  }
  hwConv = false;
  hwLastReq = 0;
}

// ---- Опрос датчиков: запрос раз в 5 с, чтение через 800 мс ----
static void hwUpdate() {
  uint32_t now = millis();
  if (!hwConv) {
    if (hwLastReq == 0 || now - hwLastReq >= 5000) {
      for (Bus& b : buses) b.dt->requestTemperatures();
      hwConv = true;
      hwLastReq = now ? now : 1;
    }
    return;
  }
  if (now - hwLastReq < 800) return;
  hwConv = false;
  for (size_t i = 0; i < sst.size() && i < cfg.sensors.size(); i++) {
    SensorState& st = sst[i];
    if (st.bus < 0) continue;
    DallasTemperature* dt = buses[st.bus].dt;
    float t = st.hasAddr ? dt->getTempC(st.addr) : dt->getTempCByIndex(cfg.sensors[i].idx);
    bool valid = (t != DEVICE_DISCONNECTED_C) && t > -55.0f && t < 125.0f;
    // 85.0 — значение сразу после включения датчика; считаем ошибкой, если это не плавный рост
    if (valid && t == 85.0f && (!st.ok || fabsf(st.temp - 85.0f) > 5.0f)) valid = false;
    if (valid) { st.temp = t; st.ok = true; st.fails = 0; }
    else { if (st.fails < 250) st.fails++; if (st.fails >= 3) st.ok = false; }
  }
  // Если на линии есть датчик без связи — раз в 15 с заново ищем устройства на шине.
  // Иначе датчик, не ответивший при включении (контакт, резистор), не находился бы до перезагрузки.
  for (size_t bi = 0; bi < buses.size(); bi++) {
    bool bad = false;
    for (size_t i = 0; i < sst.size(); i++) if (sst[i].bus == (int)bi && !sst[i].ok) bad = true;
    if (bad && now - buses[bi].lastScan > 15000) { buses[bi].lastScan = now; buses[bi].dt->begin(); }
  }
}

// ---- Поиск датчиков на настроенных линиях (для веб-интерфейса) ----
static void hwScan(JsonArray out) {
  for (Bus& b : buses) {
    b.ow->reset_search();
    uint8_t a[8];
    while (b.ow->search(a)) {
      if (OneWire::crc8(a, 7) != a[7]) continue;
      if (a[0] != 0x28 && a[0] != 0x10 && a[0] != 0x22) continue;
      JsonObject o = out.add<JsonObject>();
      o["pin"] = b.pin;
      o["addr"] = addrToStr(a);
      float t = b.dt->getTempC(a);
      if (t > -100.0f) o["temp"] = round1(t); else o["temp"] = nullptr;
    }
  }
}
