#pragma once
// ============================================================
//  Логика управления контурами
//  Приоритет решений (авто-режим):
//   защита от заморозки -> сезон -> расписание -> датчик -> термостат
// ============================================================
#include "config.h"
#include "hardware.h"
#include "logger.h"

struct CircState {
  bool     on = false;
  bool     frost = false;
  uint32_t lastChange = 0;
  String   reason = "—";
  float    temp = NAN;
  bool     sensorOk = false;
};

static std::vector<CircState> cst;
static std::vector<uint8_t>   sPrev;     // 0 неизвестно, 1 ок, 2 нет связи
static uint32_t ctlLast = 0;

static void ctlSync() {
  cst.resize(cfg.circuits.size());
  sPrev.assign(cfg.sensors.size(), 0);
}

static String f1(float v) { return String(v, 1); }

static bool inSeason(const CircuitCfg& k, int md) {
  if (k.seasonFrom <= k.seasonTo) return md >= k.seasonFrom && md <= k.seasonTo;
  return md >= k.seasonFrom || md <= k.seasonTo;      // через Новый год
}

// Разрешает ли расписание работу сейчас. Нет включённых интервалов = работает всегда.
static bool scheduleAllows(const CircuitCfg& k, int mins, int wd) {
  bool any = false;
  for (const IntervalCfg& v : k.iv) {
    if (!v.en) continue;
    any = true;
    bool in;
    if (v.on == v.off) in = (v.days >> wd) & 1;                       // круглые сутки
    else if (v.on < v.off) in = ((v.days >> wd) & 1) && mins >= v.on && mins < v.off;
    else {                                                            // через полночь
      int pd = (wd + 6) % 7;
      in = (((v.days >> wd) & 1) && mins >= v.on) || (((v.days >> pd) & 1) && mins < v.off);
    }
    if (in) return true;
  }
  return !any;
}

static void ctlUpdate() {
  uint32_t ms = millis();
  if (ms - ctlLast < 1000) return;
  ctlLast = ms;
  if (cst.size() != cfg.circuits.size() || sPrev.size() != cfg.sensors.size()) ctlSync();

  // события датчиков
  for (size_t i = 0; i < sst.size() && i < sPrev.size() && i < cfg.sensors.size(); i++) {
    uint8_t c = sst[i].ok ? 1 : (sst[i].fails >= 3 ? 2 : 0);
    if (c != sPrev[i]) {
      if (c == 2) logEvent("Датчик «" + cfg.sensors[i].name + "»: нет связи");
      else if (c == 1 && sPrev[i] == 2)
        logEvent("Датчик «" + cfg.sensors[i].name + "»: связь восстановлена, " + f1(sst[i].temp) + "°C");
      sPrev[i] = c;
    }
  }

  time_t now = time(nullptr);
  struct tm tm; localtime_r(&now, &tm);
  const bool tv = timeValid();
  const int mins = tm.tm_hour * 60 + tm.tm_min;
  const int wd = (tm.tm_wday + 6) % 7;                  // Пн = 0
  const int md = (tm.tm_mon + 1) * 100 + tm.tm_mday;

  for (size_t i = 0; i < cfg.circuits.size(); i++) {
    CircuitCfg& k = cfg.circuits[i];
    CircState& s = cst[i];
    const bool haveS = k.sensor >= 0 && k.sensor < (int)sst.size();
    const bool sOk = haveS && sst[k.sensor].ok;
    const bool pend = haveS && !sOk && sst[k.sensor].fails < 3;   // ждём первое измерение
    const float t = sOk ? sst[k.sensor].temp : NAN;
    s.temp = t; s.sensorOk = sOk;

    bool want = s.on;
    const char* why = "";
    if (!k.en || k.relay < 0) { want = false; why = "отключён"; s.frost = false; }
    else if (k.mode == 1)     { want = true;  why = "вручную"; }
    else if (k.mode == 2)     { want = false; why = "вручную"; }
    else {
      if (k.frost > 0 && sOk) {
        if (t < k.frost) s.frost = true;
        else if (t > k.frost + 1.0f) s.frost = false;
      } else s.frost = false;

      if (s.frost)                                        { want = true;  why = "защита от заморозки"; }
      else if (tv && k.seasonEn && !inSeason(k, md))      { want = false; why = "вне сезона"; }
      else if (tv && !scheduleAllows(k, mins, wd))        { want = false; why = "вне расписания"; }
      else if (!haveS)                                    { want = true;  why = "по расписанию"; }
      else if (pend)                                      { want = s.on;  why = "ожидание датчика"; }
      else if (!sOk)                                      { want = k.failsafe; why = "датчик неисправен"; }
      else {
        bool w;
        if (t <= k.target - k.hyst / 2) w = true;
        else if (t >= k.target + k.hyst / 2) w = false;
        else w = s.on;
        if (w != s.on && s.lastChange && ms - s.lastChange < (uint32_t)cfg.minSwitch * 1000UL) w = s.on;
        want = w;
        why = w ? "ниже цели" : "цель достигнута";
      }
    }
    s.reason = why;

    if (want != s.on) {
      s.on = want;
      s.lastChange = ms ? ms : 1;
      String m = "Контур «" + k.name + "»: насос " + (want ? "ВКЛ" : "ВЫКЛ") + " — " + why;
      String extra;
      if (haveS && sOk) extra += "датчик «" + cfg.sensors[k.sensor].name + "» " + f1(t) + "°C, цель " + f1(k.target) + "°C";
      if (k.relay >= 0 && k.relay < (int)cfg.relays.size()) {
        if (extra.length()) extra += ", ";
        extra += "реле «" + cfg.relays[k.relay].name + "»";
      }
      if (extra.length()) m += " (" + extra + ")";
      logEvent(m);
    }
  }

  // выходы реле: реле включено, если его хочет хотя бы один контур
  for (size_t r = 0; r < cfg.relays.size(); r++) {
    bool on = false;
    for (size_t i = 0; i < cfg.circuits.size(); i++)
      if (cfg.circuits[i].relay == (int)r && cst[i].on) on = true;
    hwSetRelay(r, on);
  }
}
