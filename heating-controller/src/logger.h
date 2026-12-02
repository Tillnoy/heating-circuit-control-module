#pragma once
// ============================================================
//  Журнал событий: кольцевой буфер в RAM + файл на LittleFS
//  Формат файла: "<unix-время>|<текст>\n"
// ============================================================
#include <Arduino.h>
#include <LittleFS.h>
#include <vector>
#include <algorithm>
#include <time.h>

#define LOG_FILE      "/log.txt"
#define LOG_MAX       200      // сколько последних событий хранить
#define LOG_FILE_MAX  30000    // при превышении файл переписывается последними LOG_MAX событиями

struct LogEntry { uint32_t ts; String text; };
static std::vector<LogEntry> logBuf;   // старые -> новые

// ============================================================
//  SD-карта (контакты SD_* на модуле экрана) — отдельная шина HSPI.
//  Журнал дублируется в файлы /logs/ГГГГ-ММ-ДД.txt (по файлу на день).
//  Карта может быть вставлена/вынута на ходу: раз в 10 с проверяется и монтируется заново.
// ============================================================
#include <SPI.h>
#include <SD.h>
#ifndef SD_SCK
#define SD_SCK  14
#endif
#ifndef SD_MISO
#define SD_MISO 34      // вход-only пин — для MISO подходит
#endif
#ifndef SD_MOSI
#define SD_MOSI 15
#endif
#ifndef SD_CS
#define SD_CS   2
#endif
#define SD_KEEP_DAYS 365     // файлы старше этого количества дней удаляются (по числу файлов)

static SPIClass sdSpi(HSPI);
static bool     sdOk = false;
static uint32_t sdLastTry = 0;
static String   sdLastDay = "";

static bool sdMount() {
  SD.end();
  sdSpi.end();
  sdSpi.begin(SD_SCK, SD_MISO, SD_MOSI, SD_CS);
  sdOk = SD.begin(SD_CS, sdSpi, 10000000);
  if (sdOk) { if (!SD.exists("/logs")) SD.mkdir("/logs"); sdLastDay = ""; }
  return sdOk;
}
// Вызывать из loop(): повторные попытки, пока карты нет
static void sdTick() {
  if (sdOk || (sdLastTry != 0 && millis() - sdLastTry < 10000)) return;
  sdLastTry = millis() ? millis() : 1;
  sdMount();
}
static void sdCleanup() {
  File d = SD.open("/logs");
  if (!d) return;
  std::vector<String> names;
  for (File f = d.openNextFile(); f; f = d.openNextFile()) if (!f.isDirectory()) names.push_back(String(f.name()));
  d.close();
  if ((int)names.size() <= SD_KEEP_DAYS) return;
  std::sort(names.begin(), names.end());
  for (size_t i = 0; i + SD_KEEP_DAYS < names.size(); i++) SD.remove(String("/logs/") + names[i]);
}
static void sdAppend(uint32_t ts, const String& text) {
  if (!sdOk) return;
  char day[16] = "no-time", stamp[24] = "--.--.---- --:--:--";
  if (ts) {
    time_t t = ts; struct tm tm; localtime_r(&t, &tm);
    strftime(day, sizeof day, "%Y-%m-%d", &tm);
    strftime(stamp, sizeof stamp, "%d.%m.%Y %H:%M:%S", &tm);
  }
  File f = SD.open(String("/logs/") + day + ".txt", FILE_APPEND);
  if (!f) { sdOk = false; sdLastTry = millis() ? millis() : 1; return; }   // карту вынули — перемонтируем позже
  size_t n = f.printf("%s  %s\r\n", stamp, text.c_str());
  f.close();
  if (!n) { sdOk = false; sdLastTry = millis() ? millis() : 1; return; }
  if (sdLastDay != day) { sdLastDay = day; sdCleanup(); }
}

#include <sys/time.h>
#if __has_include("build_time.h")
#include "build_time.h"      // создаётся скриптом tools/gen_build_time.py при каждой сборке
#endif

#define TIME_FILE "/time.txt"

static bool timeValid() { return time(nullptr) > 1700000000; }
static bool timeApprox = false;          // время приблизительное (из прошивки / сохранённое), ещё не синхронизировано
static bool ntpSynced = false;           // устанавливается колбэком SNTP
static String timeSrc = "";

// Время сборки прошивки (UTC). Без скрипта берётся __DATE__/__TIME__ в часовом поясе из настроек.
static uint32_t buildEpoch() {
#ifdef BUILD_EPOCH
  return (uint32_t)BUILD_EPOCH;
#else
  struct tm tm; memset(&tm, 0, sizeof tm);
  if (!strptime(__DATE__ " " __TIME__, "%b %d %Y %H:%M:%S", &tm)) return 1700000100UL;
  tm.tm_isdst = -1;
  return (uint32_t)mktime(&tm);
#endif
}

static void timeSaveFile() {
  if (!timeValid()) return;
  File f = LittleFS.open(TIME_FILE, "w");
  if (f) { f.print((uint32_t)time(nullptr)); f.close(); }
}

// Вызывать после setenv("TZ"): ставит время из прошивки или последнее сохранённое (что новее)
static void timeInit() {
  if (timeValid()) return;
  uint32_t t = buildEpoch(), saved = 0;
  File f = LittleFS.open(TIME_FILE, "r");
  if (f) { saved = strtoul(f.readString().c_str(), nullptr, 10); f.close(); }
  timeSrc = "прошивки";
  if (saved > t) { t = saved; timeSrc = "сохранённое"; }
  struct timeval tv; tv.tv_sec = t; tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
  timeApprox = true;
}

static void timeSet(uint32_t t) {
  struct timeval tv; tv.tv_sec = t; tv.tv_usec = 0;
  settimeofday(&tv, nullptr);
  timeApprox = false;
  timeSaveFile();
}

static void logRewrite() {
  File f = LittleFS.open(LOG_FILE, "w");
  if (!f) return;
  for (const LogEntry& e : logBuf) f.printf("%u|%s\n", (unsigned)e.ts, e.text.c_str());
  f.close();
}

static void logLoad() {
  File f = LittleFS.open(LOG_FILE, "r");
  if (!f) return;
  while (f.available()) {
    String l = f.readStringUntil('\n');
    int p = l.indexOf('|');
    if (p < 1) continue;
    LogEntry e;
    e.ts = strtoul(l.substring(0, p).c_str(), nullptr, 10);
    e.text = l.substring(p + 1);
    e.text.trim();
    logBuf.push_back(e);
    if (logBuf.size() > LOG_MAX) logBuf.erase(logBuf.begin());
  }
  f.close();
}

static void logEvent(String text) {
  text.replace("|", "/"); text.replace("\n", " "); text.replace("\r", " ");
  LogEntry e;
  e.ts = timeValid() ? (uint32_t)time(nullptr) : 0;
  e.text = text;
  logBuf.push_back(e);
  if (logBuf.size() > LOG_MAX) logBuf.erase(logBuf.begin());
  Serial.println(text);
  sdAppend(e.ts, e.text);
  File f = LittleFS.open(LOG_FILE, "a");
  if (f) {
    f.printf("%u|%s\n", (unsigned)e.ts, e.text.c_str());
    size_t sz = f.size();
    f.close();
    if (sz > LOG_FILE_MAX) logRewrite();
  }
}

static void logClear() {
  logBuf.clear();
  LittleFS.remove(LOG_FILE);
}
