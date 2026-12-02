// Контроллер отопления на ESP32: 3+ контура, DS18B20, реле, экран ILI9341, энкодер, веб-интерфейс
#include <Arduino.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include "config.h"
#include "logger.h"
#include "hardware.h"
#include "control.h"
#include "ui.h"
#include "web.h"

static uint32_t wifiStart = 0;
static bool wasConn = false, mdnsOn = false, ntpLogged = false;
static uint32_t lastTimeSave = 0;

static void startAP() {
  WiFi.mode(cfg.wifiSsid.length() ? WIFI_AP_STA : WIFI_AP);
  WiFi.softAP(AP_SSID, AP_PASS);
  apMode = true;
  logEvent(String("Точка доступа ") + AP_SSID + ", IP " + WiFi.softAPIP().toString());
}

static void wifiBegin() {
  WiFi.persistent(false);
  WiFi.setHostname(cfg.host.c_str());
  if (cfg.wifiSsid.length()) {
    WiFi.mode(WIFI_STA);
    WiFi.setAutoReconnect(true);
    WiFi.begin(cfg.wifiSsid.c_str(), cfg.wifiPass.c_str());
    wifiStart = millis();
    apMode = false;
  } else startAP();
}

static void wifiTick() {
  bool c = WiFi.status() == WL_CONNECTED;
  if (c && !wasConn) {
    wasConn = true;
    logEvent("Wi-Fi подключён, IP " + WiFi.localIP().toString());
    applyTime();
    if (!mdnsOn) { mdnsOn = MDNS.begin(cfg.host.c_str()); if (mdnsOn) MDNS.addService("http", "tcp", 80); }
    if (apMode) { WiFi.softAPdisconnect(true); WiFi.mode(WIFI_STA); apMode = false; }
  }
  if (!c && wasConn) { wasConn = false; wifiStart = millis(); logEvent("Wi-Fi потерян"); }
  // не подключились за 30 с — поднимаем точку доступа для настройки (работа контроллера не прерывается)
  if (!c && !apMode && cfg.wifiSsid.length() && millis() - wifiStart > 30000UL) startAP();
}

static void housekeeping() {
  sdTick();
  if (cfgDirty && millis() - cfgDirtyAt > 2000) {
    cfgDirty = false;
    saveConfig();
    logEvent("Настройки сохранены");
  }
  if (ntpSynced && !ntpLogged) {
    ntpLogged = true; timeApprox = false; timeSaveFile();
    logEvent("Время синхронизировано по NTP");
  }
  if (timeValid() && millis() - lastTimeSave > 600000UL) { lastTimeSave = millis(); timeSaveFile(); }   // раз в 10 минут
}

void setup() {
  Serial.begin(115200);
  LittleFS.begin(true);                 // true = отформатировать при первом запуске
  loadConfig();
  hwApply();                            // реле сразу в безопасное состояние (выкл)
  setenv("TZ", cfg.tz.c_str(), 1); tzset();
  timeInit();                           // время из прошивки / сохранённое, пока нет NTP
  logLoad();
  sdTick();                             // SD-карта (если есть): архив журнала
  uiBegin();
  ctlSync();
  logEvent("Запуск контроллера");
  if (timeApprox) logEvent(String("Время взято из ") + timeSrc + " (приблизительно, уточнится по NTP или вручную в вебе)");
  wifiBegin();
  webBegin();
}

void loop() {
  hwUpdate();
  ctlUpdate();
  uiUpdate();
  webLoop();
  wifiTick();
  housekeeping();
  delay(1);
}
