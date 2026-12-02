#pragma once
// ============================================================
//  Интерфейс на экране ILI9341 240x320 + управление энкодером EC11
//  Экраны: главный (список контуров) -> редактор контура -> инфо
//  Энкодер: вращение = выбор / изменение, клик = войти/выйти из правки,
//           удержание = назад.
// ============================================================
#include <TFT_eSPI.h>
#include <U8g2_for_TFT_eSPI.h>
#include <WiFi.h>
#include "config.h"
#include "hardware.h"
#include "control.h"

// Если энкодер крутится в обратную сторону — поставь -DENC_INVERT=1 в build_flags
#ifndef ENC_INVERT
#define ENC_INVERT 0
#endif
// Поворот экрана: 1 или 3 (оба горизонтальные). Если вверх ногами — -DUI_ROTATION=3 в platformio.ini.
#ifndef UI_ROTATION
#define UI_ROTATION 1
#endif

#define COL(r, g, b) ((uint16_t)((((r) & 0xF8) << 8) | (((g) & 0xFC) << 3) | ((b) >> 3)))
#define C_BG    COL(13, 19, 32)      // фон страницы
#define C_HDR   COL(24, 52, 104)     // шапка
#define C_ROW   COL(24, 33, 52)      // чётные строки (как карточки в вебе)
#define C_SEL   COL(31, 111, 235)    // выбранный элемент (акцент)
#define C_EDIT  COL(235, 130, 20)    // элемент в режиме правки
#define C_TXT   COL(242, 246, 252)   // основной текст
#define C_DIM   COL(150, 162, 186)   // второстепенный текст
#define C_OK    COL(47, 191, 113)    // насос включён / ок
#define C_ERR   COL(240, 96, 90)     // ошибка
#define C_LINE  COL(60, 78, 112)     // линии
#define C_DARK  COL(6, 24, 14)       // текст на зелёной плашке

static TFT_eSPI tft = TFT_eSPI();
static U8g2_for_TFT_eSPI u8;
// Кириллические шрифты U8g2. Если при сборке ругается на имя шрифта — замени F_BODY на u8g2_font_8x13_t_cyrillic, F_BIG на u8g2_font_unifont_t_cyrillic
#define F_BODY u8g2_font_9x15_t_cyrillic
#define F_BIG  u8g2_font_10x20_t_cyrillic

enum Screen { S_MAIN, S_EDIT, S_INFO, S_LOG, S_SET };
static Screen   scr = S_MAIN;
static int      curMain = 0, mainTop = 0;
static int      ec = 0;               // редактируемый контур
static int      cur = 0;              // выбранный элемент на экране правки
static bool     editing = false;
static bool     fullRedraw = true;
static uint32_t lastInput = 0;
static String   sigs[12];

// ---------------- Энкодер (прерывания, полношаговая таблица) ----------------
#define R_START 0x0
#define R_CW_FINAL 0x1
#define R_CW_BEGIN 0x2
#define R_CW_NEXT 0x3
#define R_CCW_BEGIN 0x4
#define R_CCW_FINAL 0x5
#define R_CCW_NEXT 0x6
#define DIR_CW 0x10
#define DIR_CCW 0x20
static const DRAM_ATTR uint8_t encTable[7][4] = {
  {R_START,    R_CW_BEGIN,  R_CCW_BEGIN, R_START},
  {R_CW_NEXT,  R_START,     R_CW_FINAL,  R_START | DIR_CW},
  {R_CW_NEXT,  R_CW_BEGIN,  R_START,     R_START},
  {R_CW_NEXT,  R_CW_BEGIN,  R_CW_FINAL,  R_START},
  {R_CCW_NEXT, R_START,     R_CCW_BEGIN, R_START},
  {R_CCW_NEXT, R_CCW_FINAL, R_START,     R_START | DIR_CCW},
  {R_CCW_NEXT, R_CCW_FINAL, R_CCW_BEGIN, R_START},
};
static volatile uint8_t encState = 0;
static volatile int8_t  encDelta = 0;

static void IRAM_ATTR encISR() {
  uint8_t ps = (gpio_get_level((gpio_num_t)PIN_ENC_B) << 1) | gpio_get_level((gpio_num_t)PIN_ENC_A);
  encState = encTable[encState & 0xF][ps];
  uint8_t r = encState & 0x30;
  if (r == DIR_CW) encDelta = encDelta + 1;
  else if (r == DIR_CCW) encDelta = encDelta - 1;
}

// кнопка: 0 ничего, 1 короткое нажатие, 2 удержание
static int btnPoll() {
  static bool down = false, fired = false;
  static uint32_t t0 = 0;
  bool p = digitalRead(PIN_ENC_SW) == LOW;
  uint32_t now = millis();
  if (p && !down) { down = true; fired = false; t0 = now; }
  else if (p && down && !fired && now - t0 > 800) { fired = true; return 2; }
  else if (!p && down) {
    down = false;
    if (!fired && now - t0 > 30) return 1;
  }
  return 0;
}

// ---------------- Рисование ----------------
static String two(int v) { return v < 10 ? "0" + String(v) : String(v); }

// Фон под текстом: библиотека шрифтов заливает ячейку букв цветом фона (по умолчанию чёрным),
// поэтому всегда подкладываем цвет текущей строки. gRow — цвет строки, gBg — одноразовый
// фон для ближайшего текста (например, подсветка выбранного поля).
static uint16_t gRow = C_BG, gBg = C_BG;
static void setRowBg(uint16_t c) { gRow = gBg = c; }
static void uText(int x, int y, const String& s, uint16_t fg, const uint8_t* f = F_BODY) {
  u8.setFont(f);
  u8.setFontMode(1);
  u8.setForegroundColor(fg);
  u8.setBackgroundColor(gBg);
  u8.drawUTF8(x, y, s.c_str());
  gBg = gRow;
}
static int uW(const String& s, const uint8_t* f = F_BODY) { u8.setFont(f); return u8.getUTF8Width(s.c_str()); }
static void uCenter(int x0, int x1, int y, const String& s, uint16_t fg, const uint8_t* f = F_BODY) {
  uText(x0 + (x1 - x0 - uW(s, f)) / 2, y, s, fg, f);
}
// температура с кружком градуса (в шрифте нет знака °)
static int drawTemp(int x, int y, float t, uint16_t fg) {
  String s = String(t, 1);
  int w = uW(s);
  uint16_t b = gBg;
  uText(x, y, s, fg);
  gBg = b;
  tft.drawCircle(x + w + 3, y - 9, 2, fg);
  uText(x + w + 7, y, "C", fg);
  return w + 16;
}
static bool sig(int r, const String& s) {
  if (sigs[r] == s) return false;
  sigs[r] = s; return true;
}
static void resetSigs() { for (auto& s : sigs) s = "\x01"; }

// ---------------- Вспомогательное: сон экрана, журнал ----------------
// Мелкий шрифт для журнала (если имя не найдено при сборке — u8g2_font_6x12_t_cyrillic)
#define F_SMALL u8g2_font_6x13_t_cyrillic
#define LOG_VIS 6                     // сколько записей журнала помещается на экране

static int  logTop = 0;               // номер первой показанной записи (0 = самая новая)
static bool confirmOn = false;        // окно «Очистить журнал?»
static int  confirmSel = 1;           // 0 = Да, 1 = Нет
static int  setCur = 0;               // выбранная строка на экране настроек
static bool setEditing = false;

static String fmtSleep(uint16_t s) {
  if (s == 0) return "Откл";
  if (s < 60 || s % 60) return String(s) + " с";
  return String(s / 60) + " мин";
}
// следующее значение сна из набора 0/10/15/30/60/120/300/600 с
static uint16_t nextSleep(uint16_t cur, int sgn) {
  static const uint16_t P[] = {0, 10, 15, 30, 60, 120, 300, 600};
  const int n = sizeof(P) / sizeof(P[0]);
  if (sgn > 0) { for (int i = 0; i < n; i++) if (P[i] > cur) return P[i]; return P[n - 1]; }
  for (int i = n - 1; i >= 0; i--) if (P[i] < cur) return P[i];
  return 0;
}
static String logTs(uint32_t ts) {
  if (!ts) return "--.-- --:--";
  time_t t = ts; struct tm tm; localtime_r(&t, &tm);
  return two(tm.tm_mday) + "." + two(tm.tm_mon + 1) + " " + two(tm.tm_hour) + ":" + two(tm.tm_min);
}
// в мелком шрифте нет кавычек-«ёлочек», длинного тире и градуса
static String logAscii(String s) {
  s.replace("«", "\""); s.replace("»", "\""); s.replace("—", "-"); s.replace("°", "");
  return s;
}
static int utf8Len(const String& s) {
  int n = 0;
  for (unsigned i = 0; i < s.length(); i++) if (((uint8_t)s[i] & 0xC0) != 0x80) n++;
  return n;
}
static String utf8Sub(const String& s, int from, int cnt) {
  int ch = 0; unsigned start = s.length(), end = s.length();
  for (unsigned i = 0; i < s.length(); i++) {
    if (((uint8_t)s[i] & 0xC0) != 0x80) {
      if (ch == from) start = i;
      if (ch == from + cnt) { end = i; break; }
      ch++;
    }
  }
  return start < end ? s.substring(start, end) : String("");
}

// ---------------- Главный экран ----------------
static void drawMain() {
  const int n = cfg.circuits.size();
  const int total = n + 3;          // + строки "Журнал", "Экран", "Инфо"
  const int VIS = 7;
  if (curMain >= total) curMain = total - 1;
  if (curMain < mainTop) mainTop = curMain;
  if (curMain >= mainTop + VIS) mainTop = curMain - VIS + 1;

  time_t now = time(nullptr); struct tm t; localtime_r(&now, &t);
  String ts = timeValid() ? String(timeApprox ? "~" : "") + two(t.tm_hour) + ":" + two(t.tm_min) + "  " + two(t.tm_mday) + "." + two(t.tm_mon + 1) : String("--:--");
  int wst = WiFi.status() == WL_CONNECTED ? 1 : (apMode ? 2 : 0);
  if (sig(11, "H" + ts + String(wst))) {
    tft.fillRect(0, 0, 320, 28, C_HDR);
    setRowBg(C_HDR);
    tft.drawFastVLine(120, 0, 28, C_LINE);
    uText(10, 19, "Контур", C_TXT, F_BIG);
    uText(128, 19, "Время " + ts, C_TXT);
    uint16_t wc = wst == 1 ? C_OK : (wst == 2 ? COL(240, 190, 60) : C_ERR);
    tft.fillCircle(306, 14, 5, wc);
  }

  for (int v = 0; v < VIS; v++) {
    int idx = mainTop + v, y = 28 + v * 30;
    bool sel = idx == curMain;
    String s;
    if (idx < n) {
      const CircuitCfg& k = cfg.circuits[idx];
      const CircState& c = cst[idx];
      s = "C" + String(idx) + "|" + (sel ? 1 : 0) + "|" + k.name + "|" + (c.sensorOk ? String(c.temp, 1) : String("E")) + "|" +
          String(k.target, 1) + "|" + (c.on ? 1 : 0) + "|" + k.mode + "|" + (k.en ? 1 : 0) + "|" + k.sensor;
    } else if (idx == n) {
      s = "L|" + String(sel ? 1 : 0) + "|" + String((int)logBuf.size());
    } else if (idx == n + 1) {
      s = "S|" + String(sel ? 1 : 0) + "|" + String(cfg.sleepSec);
    } else if (idx == n + 2) {
      s = "I|" + String(sel ? 1 : 0) + "|" + WiFi.localIP().toString();
    } else s = "-";
    if (!sig(v, s)) continue;

    uint16_t bg = sel ? C_SEL : ((v & 1) ? C_ROW : C_BG);
    tft.fillRect(0, y, 320, 30, bg);
    setRowBg(bg);
    if (idx > n + 2) continue;
    if (idx == n) {
      String c = String((int)logBuf.size()) + " соб.";
      uText(12, y + 20, "Журнал", C_TXT);
      uText(308 - uW(c), y + 20, c, C_DIM);
      continue;
    }
    if (idx == n + 1) {
      String c = fmtSleep(cfg.sleepSec);
      uText(12, y + 20, "Экран: сон", C_TXT);
      uText(308 - uW(c), y + 20, c, C_DIM);
      continue;
    }
    if (idx == n + 2) {
      uText(12, y + 20, "Инфо / сеть", C_TXT);
      uText(150, y + 20, apMode ? String(AP_SSID) : WiFi.localIP().toString(), C_DIM);
      continue;
    }
    const CircuitCfg& k = cfg.circuits[idx];
    const CircState& c = cst[idx];
    tft.drawRect(6, y + 6, 18, 18, sel ? C_TXT : C_DIM);
    uText(11, y + 20, String(idx + 1), C_TXT);
    uText(32, y + 20, truncUtf8(k.name, 8), C_TXT);
    if (k.sensor < 0) uText(114, y + 20, "—", C_DIM);
    else if (c.sensorOk) drawTemp(114, y + 20, c.temp, C_TXT);
    else uText(114, y + 20, "ОШИБКА", C_ERR);
    if (k.mode == 0 && k.en) uText(176, y + 20, "(" + String(k.target, 1) + ")", C_DIM);
    // состояние насоса
    if (!k.en) uText(248, y + 20, "ОТКЛ", C_DIM);
    else if (c.on) { tft.fillRoundRect(242, y + 4, 70, 22, 4, C_OK); gBg = C_OK; uCenter(242, 312, y + 20, k.mode ? "ВКЛ*" : "ВКЛ", C_DARK); }
    else { tft.drawRoundRect(242, y + 4, 70, 22, 4, C_DIM); uCenter(242, 312, y + 20, k.mode ? "ВЫКЛ*" : "ВЫКЛ", C_DIM); }
  }
}

// ---------------- Экран редактирования контура ----------------
enum { I_NAV, I_MODE, I_TARGET, I_ONH, I_ONM, I_OFFH, I_OFFM, I_IVEN, I_IVDEL, I_ADD, I_BACK };
struct Item { uint8_t kind, iv; };
static Item items[48];
static int nItems = 0;

static void buildItems() {
  nItems = 0;
  auto add = [&](uint8_t k, uint8_t v = 0) { items[nItems].kind = k; items[nItems].iv = v; nItems++; };
  add(I_NAV); add(I_MODE); add(I_TARGET);
  if (ec < (int)cfg.circuits.size()) {
    const CircuitCfg& k = cfg.circuits[ec];
    for (int i = 0; i < (int)k.iv.size() && i < MAX_INTERVALS; i++) {
      add(I_ONH, i); add(I_ONM, i); add(I_OFFH, i); add(I_OFFM, i); add(I_IVEN, i); add(I_IVDEL, i);
    }
  }
  add(I_ADD); add(I_BACK);
  if (cur >= nItems) cur = nItems - 1;
}
static bool isSel(uint8_t kind, uint8_t iv = 0) {
  return cur < nItems && items[cur].kind == kind && items[cur].iv == iv;
}
static void fieldBg(int x, int ry, int w, bool sel) {
  if (sel) {
    uint16_t c = editing ? C_EDIT : C_SEL;
    tft.fillRoundRect(x - 4, ry + 3, w + 8, 22, 4, c);
    gBg = c;                 // текст в выбранном поле рисуется на цвете подсветки
  } else gBg = gRow;
}

static void drawEdit() {
  if (ec >= (int)cfg.circuits.size()) { scr = S_MAIN; fullRedraw = true; return; }
  const CircuitCfg& k = cfg.circuits[ec];
  const CircState& c = cst[ec];
  const char* modes[3] = {"Авто", "Вкл", "Выкл"};

  // Строка 0: < Контур N >
  {
    bool sel = isSel(I_NAV);
    String s = "0|" + String(ec) + k.name + String(sel ? 1 : 0) + String(editing ? 1 : 0);
    if (sig(0, s)) {
      tft.fillRect(0, 0, 320, 28, C_HDR);
      setRowBg(C_HDR);
      String title = "<  " + truncUtf8(k.name, 12) + "  >";
      int w = uW(title, F_BIG), x = (320 - w) / 2;
      fieldBg(x, 0, w, sel);
      uText(x, 20, title, C_TXT, F_BIG);
    }
  }
  // Строка 1: режим + текущее состояние
  {
    bool sel = isSel(I_MODE);
    String s = "1|" + String(k.mode) + String(sel ? 1 : 0) + String(editing ? 1 : 0) + (c.sensorOk ? String(c.temp, 1) : String("E")) + String(c.on ? 1 : 0);
    if (sig(1, s)) {
      tft.fillRect(0, 28, 320, 28, C_BG);
      setRowBg(C_BG);
      uText(8, 47, "Режим", C_DIM);
      fieldBg(78, 28, uW(modes[k.mode % 3]), sel);
      uText(78, 47, modes[k.mode % 3], C_TXT);
      if (c.sensorOk) { uText(170, 47, "сейчас", C_DIM); drawTemp(226, 47, c.temp, C_TXT); }
      else uText(170, 47, k.sensor < 0 ? "без датчика" : "ошибка датчика", C_ERR);
    }
  }
  // Строка 2: целевая температура + шкала
  {
    bool sel = isSel(I_TARGET);
    String s = "2|" + String(k.target, 1) + String(sel ? 1 : 0) + String(editing ? 1 : 0);
    if (sig(2, s)) {
      tft.fillRect(0, 56, 320, 28, C_ROW);
      setRowBg(C_ROW);
      uText(8, 75, "Цель", C_DIM);
      int w = uW(String(k.target, 1)) + 16;
      fieldBg(78, 56, w, sel);
      drawTemp(78, 75, k.target, C_TXT);
      float fr = constrain((k.target - 10.0f) / 30.0f, 0.0f, 1.0f);
      int filled = (int)(fr * 7.0f + 0.5f);
      for (int i = 0; i < 7; i++) {
        int bx = 176 + i * 20, bh = 8 + i * 2;
        if (i < filled) tft.fillRect(bx, 56 + 25 - bh, 14, bh, C_OK);
        else tft.drawRect(bx, 56 + 25 - bh, 14, bh, C_DIM);
      }
    }
  }
  // Строки 3..6: интервалы
  for (int j = 0; j < MAX_INTERVALS; j++) {
    int ry = 84 + j * 28;
    String s;
    if (j < (int)k.iv.size()) {
      const IntervalCfg& v = k.iv[j];
      s = "V" + String(j) + "|" + String(v.on) + "|" + String(v.off) + "|" + (v.en ? 1 : 0) + "|" + (editing ? 1 : 0) +
          "|" + (cur < nItems && items[cur].iv == j ? String(items[cur].kind) : String("x")) + "|" + String(ec);
    } else if (j == 0) s = "Z|" + String(k.iv.size()) + String(ec);
    else s = "-" + String(j);
    if (!sig(3 + j, s)) continue;
    { uint16_t rb = (j & 1) ? C_BG : C_ROW; tft.fillRect(0, ry, 320, 28, rb); setRowBg(rb); }
    if (j >= (int)k.iv.size()) {
      if (j == 0) uText(8, ry + 19, "Интервалов нет: работает всегда", C_DIM);
      continue;
    }
    const IntervalCfg& v = k.iv[j];
    uint16_t dim = v.en ? C_TXT : C_DIM;
    uText(6, ry + 19, "ВКЛ", C_DIM);
    fieldBg(44, ry, 18, isSel(I_ONH, j));  uText(44, ry + 19, two(v.on / 60), dim);
    uText(62, ry + 19, ":", dim);
    fieldBg(71, ry, 18, isSel(I_ONM, j));  uText(71, ry + 19, two(v.on % 60), dim);
    uText(104, ry + 19, "ВЫКЛ", C_DIM);
    fieldBg(148, ry, 18, isSel(I_OFFH, j)); uText(148, ry + 19, two(v.off / 60), dim);
    uText(166, ry + 19, ":", dim);
    fieldBg(175, ry, 18, isSel(I_OFFM, j)); uText(175, ry + 19, two(v.off % 60), dim);
    // галочка активности
    fieldBg(214, ry, 16, isSel(I_IVEN, j));
    tft.drawRect(214, ry + 6, 16, 16, C_TXT);
    if (v.en) tft.fillRect(217, ry + 9, 10, 10, C_OK);
    // удаление
    fieldBg(254, ry, 45, isSel(I_IVDEL, j));
    uText(254, ry + 19, "Удал.", C_ERR);
  }
  // Строка 7: кнопки
  {
    String s = "B|" + String(cur < nItems ? items[cur].kind : 0) + String(k.iv.size()) + String(editing ? 1 : 0);
    if (sig(7, s)) {
      tft.fillRect(0, 196, 320, 28, C_BG);
      setRowBg(C_BG);
      bool full = (int)k.iv.size() >= MAX_INTERVALS;
      fieldBg(16, 196, 108, isSel(I_ADD));
      uText(16, 215, "[+] Добавить", full ? C_DIM : C_TXT);
      fieldBg(240, 196, 45, isSel(I_BACK));
      uText(240, 215, "Назад", C_TXT);
    }
  }
  // Подсказка
  if (sig(8, editing ? "e" : "n")) {
    tft.fillRect(0, 224, 320, 16, C_BG);
    setRowBg(C_BG);
    uText(6, 236, editing ? "Вращайте: изменить  Клик: готово" : "Вращ:выбор Клик:правка Держ:назад", C_DIM);
  }
}

// ---------------- Экран информации ----------------
static void drawInfo() {
  static uint32_t lastSec = 0;
  uint32_t up = millis() / 1000;
  int bad = 0;
  for (auto& s : sst) if (!s.ok) bad++;
  time_t now = time(nullptr); struct tm t; localtime_r(&now, &t);
  String ts = timeValid() ? two(t.tm_mday) + "." + two(t.tm_mon + 1) + "." + String(t.tm_year + 1900) + " " + two(t.tm_hour) + ":" + two(t.tm_min) : String("нет (ждём NTP)");
  String l[8];
  l[0] = String("Wi-Fi: ") + (WiFi.status() == WL_CONNECTED ? WiFi.SSID() : (apMode ? String("точка ") + AP_SSID : String("нет связи")));
  l[1] = "IP: " + (WiFi.status() == WL_CONNECTED ? WiFi.localIP().toString() : WiFi.softAPIP().toString());
  l[2] = "Адрес: http://" + cfg.host + ".local";
  l[3] = "Время: " + ts;
  l[4] = "Работа: " + String(up / 86400) + "д " + two((up / 3600) % 24) + ":" + two((up / 60) % 60);
  l[5] = "Датчики: " + String((int)sst.size() - bad) + " ок, " + String(bad) + " ошибок";
  l[6] = "Память: " + String(ESP.getFreeHeap() / 1024) + " КБ свободно";
  l[7] = String("SD-карта: ") + (sdOk ? "пишется" : "нет");
  if (sig(0, "INFOH")) {
    tft.fillRect(0, 0, 320, 28, C_HDR);
    setRowBg(C_HDR);
    uText(10, 20, "Инфо / сеть", C_TXT, F_BIG);
  }
  (void)lastSec;
  for (int i = 0; i < 8; i++) {
    if (!sig(1 + i, l[i])) continue;
    int y = 32 + i * 25;
    { uint16_t rb = (i & 1) ? C_BG : C_ROW; tft.fillRect(0, y, 320, 25, rb); setRowBg(rb); }
    uText(8, y + 18, l[i], C_TXT);
  }
  if (sig(9, "hint")) { setRowBg(C_BG); uText(6, 236, "Клик или удержание: назад", C_DIM); }
}

// ---------------- Экран журнала ----------------
static void drawLog() {
  const int N = logBuf.size();
  int maxTop = N > LOG_VIS ? N - LOG_VIS : 0;
  if (logTop > maxTop) logTop = maxTop;
  if (logTop < 0) logTop = 0;

  String cnt = N ? String(logTop + 1) + "-" + String(min(N, logTop + LOG_VIS)) + "/" + String(N) : String("0");
  if (sig(0, "LH" + cnt)) {
    tft.fillRect(0, 0, 320, 28, C_HDR);
    setRowBg(C_HDR);
    uText(10, 20, "Журнал", C_TXT, F_BIG);
    uText(310 - uW(cnt), 19, cnt, C_DIM);
  }
  for (int v = 0; v < LOG_VIS; v++) {
    int idx = logTop + v, y = 28 + v * 32;
    String s = "-";
    if (idx < N) { const LogEntry& e = logBuf[N - 1 - idx]; s = String(e.ts) + "|" + e.text; }
    else if (N == 0 && v == 0) s = "EMPTY";
    if (!sig(1 + v, s)) continue;
    uint16_t rb = (v & 1) ? C_BG : C_ROW;
    tft.fillRect(0, y, 320, 32, rb);
    setRowBg(rb);
    if (idx < N) {
      const LogEntry& e = logBuf[N - 1 - idx];
      String t = logAscii(e.text);
      int len = utf8Len(t);
      uText(4, y + 13, logTs(e.ts), C_DIM, F_SMALL);
      uText(76, y + 13, utf8Sub(t, 0, 40), C_TXT, F_SMALL);
      if (len > 40) uText(4, y + 28, utf8Sub(t, 40, len > 92 ? 49 : 52) + (len > 92 ? "..." : ""), C_TXT, F_SMALL);
    } else if (N == 0 && v == 0) {
      uText(10, y + 20, "Журнал пуст", C_DIM);
    }
  }
  if (sig(8, "LF")) {
    tft.fillRect(0, 224, 320, 16, C_BG);
    setRowBg(C_BG);
    uText(6, 236, "Вращ:листать Клик:очист. Держ:назад", C_DIM);
  }
}

// ---------------- Экран настроек экрана ----------------
static void drawSet() {
  if (sig(0, "SH")) {
    tft.fillRect(0, 0, 320, 28, C_HDR);
    setRowBg(C_HDR);
    uText(10, 20, "Экран", C_TXT, F_BIG);
  }
  const char* names[3] = {"Сон экрана", "Очистить журнал", "Назад"};
  for (int i = 0; i < 3; i++) {
    int y = 40 + i * 48;
    bool sel = setCur == i;
    String val = i == 0 ? fmtSleep(cfg.sleepSec) : (i == 1 ? String((int)logBuf.size()) + " соб." : String(""));
    if (!sig(1 + i, String(i) + "|" + (sel ? 1 : 0) + "|" + (setEditing ? 1 : 0) + "|" + val)) continue;
    tft.fillRect(0, y - 4, 320, 48, C_BG);
    uint16_t bg = sel ? ((i == 0 && setEditing) ? C_EDIT : C_SEL) : C_ROW;
    tft.fillRoundRect(8, y, 304, 40, 6, bg);
    setRowBg(bg);
    uText(20, y + 26, names[i], C_TXT);
    if (val.length()) uText(300 - uW(val), y + 26, val, (i == 1 && !sel) ? C_DIM : C_TXT);
  }
  String bl = cfg.blPin >= 0 ? "Подсветка: GPIO" + String(cfg.blPin) : String("Пин подсветки задаётся в вебе");
  if (sig(5, bl)) {
    tft.fillRect(0, 186, 320, 24, C_BG);
    setRowBg(C_BG);
    uText(8, 204, bl, C_DIM);
  }
  if (sig(6, setEditing ? "e" : "n")) {
    tft.fillRect(0, 224, 320, 16, C_BG);
    setRowBg(C_BG);
    uText(6, 236, setEditing ? "Вращайте: изменить  Клик: готово" : "Вращ:выбор Клик:правка Держ:назад", C_DIM);
  }
}

// ---------------- Окно подтверждения очистки журнала ----------------
static void drawConfirm() {
  if (!sig(10, "CF" + String(confirmSel) + String((int)logBuf.size()))) return;
  tft.fillRoundRect(40, 70, 240, 100, 8, C_ROW);
  tft.drawRoundRect(40, 70, 240, 100, 8, C_SEL);
  setRowBg(C_ROW);
  uCenter(40, 280, 104, "Очистить журнал?", C_TXT);
  bool yes = confirmSel == 0;
  tft.fillRoundRect(70, 124, 80, 32, 6, yes ? C_ERR : C_BG);
  tft.fillRoundRect(170, 124, 80, 32, 6, yes ? C_BG : C_SEL);
  gBg = yes ? C_ERR : C_BG; uCenter(70, 150, 146, "Да", C_TXT);
  gBg = yes ? C_BG : C_SEL; uCenter(170, 250, 146, "Нет", C_TXT);
}

// ---------------- Обработка ввода ----------------
static void goMain() { scr = S_MAIN; editing = false; confirmOn = false; setEditing = false; fullRedraw = true; }

static void editApply(int sgn, int stepMul) {
  CircuitCfg& k = cfg.circuits[ec];
  const Item it = items[cur];
  switch (it.kind) {
    case I_NAV: {
      int n = cfg.circuits.size();
      ec = (ec + sgn + n) % n; cur = 0; buildItems();
      break;
    }
    case I_MODE: k.mode = (k.mode + (sgn > 0 ? 1 : 2)) % 3; markCfgDirty(); break;
    case I_TARGET: k.target = constrain(k.target + 0.5f * sgn * stepMul, 5.0f, 85.0f); markCfgDirty(); break;
    default: {
      if (it.iv >= k.iv.size()) break;
      IntervalCfg& v = k.iv[it.iv];
      uint16_t* p = (it.kind == I_ONH || it.kind == I_ONM) ? &v.on : &v.off;
      int h = *p / 60, m = *p % 60;
      if (it.kind == I_ONH || it.kind == I_OFFH) h = (h + sgn + 24) % 24;
      else if (it.kind == I_ONM || it.kind == I_OFFM) m = (m + 5 * sgn + 60) % 60;
      else break;
      *p = h * 60 + m; markCfgDirty();
    }
  }
}

static void handleRotate(int d) {
  static uint32_t lastRot = 0;
  uint32_t now = millis();
  int mul = (now - lastRot < 50) ? 5 : ((now - lastRot < 120) ? 2 : 1);
  lastRot = now;
  int sgn = d > 0 ? 1 : -1;
  if (confirmOn) { confirmSel ^= 1; return; }          // в окне подтверждения вращение переключает Да/Нет
  for (int i = 0; i < abs(d); i++) {
    if (scr == S_MAIN) {
      int total = cfg.circuits.size() + 3;
      curMain = (curMain + sgn + total) % total;
    } else if (scr == S_LOG) {
      int maxTop = (int)logBuf.size() > LOG_VIS ? (int)logBuf.size() - LOG_VIS : 0;
      logTop = constrain(logTop + sgn * mul, 0, maxTop);
    } else if (scr == S_SET) {
      if (setEditing) { cfg.sleepSec = nextSleep(cfg.sleepSec, sgn); markCfgDirty(); }
      else setCur = (setCur + sgn + 3) % 3;
    } else if (scr == S_EDIT) {
      if (editing) editApply(sgn, mul);
      else cur = (cur + sgn + nItems) % nItems;
    }
  }
}

static void handleClick(int b) {
  if (confirmOn) {                                      // окно «Очистить журнал?»
    if (b == 1 && confirmSel == 0) { logClear(); logEvent("Журнал очищен (экран)"); logTop = 0; }
    confirmOn = false; fullRedraw = true;
    return;
  }
  if (scr == S_INFO) { goMain(); return; }
  if (scr == S_LOG) {
    if (b == 2) goMain();
    else { confirmOn = true; confirmSel = 1; }
    return;
  }
  if (scr == S_SET) {
    if (b == 2) { if (setEditing) setEditing = false; else { markCfgDirty(); goMain(); } return; }
    if (setCur == 0) setEditing = !setEditing;
    else if (setCur == 1) { confirmOn = true; confirmSel = 1; }
    else { markCfgDirty(); goMain(); }
    return;
  }
  if (scr == S_MAIN) {
    if (b != 1) return;
    int n = cfg.circuits.size();
    if (curMain < n) { ec = curMain; cur = 0; editing = false; buildItems(); scr = S_EDIT; fullRedraw = true; }
    else if (curMain == n) { scr = S_LOG; logTop = 0; fullRedraw = true; }
    else if (curMain == n + 1) { scr = S_SET; setCur = 0; setEditing = false; fullRedraw = true; }
    else { scr = S_INFO; fullRedraw = true; }
    return;
  }
  // S_EDIT
  if (b == 2) { if (editing) editing = false; else { markCfgDirty(); goMain(); } return; }
  CircuitCfg& k = cfg.circuits[ec];
  const Item it = items[cur];
  switch (it.kind) {
    case I_IVEN: if (it.iv < k.iv.size()) { k.iv[it.iv].en = !k.iv[it.iv].en; markCfgDirty(); } break;
    case I_IVDEL:
      if (it.iv < k.iv.size()) { k.iv.erase(k.iv.begin() + it.iv); markCfgDirty(); buildItems();
        for (int i = 0; i < nItems; i++) if (items[i].kind == I_ADD) cur = i; }
      break;
    case I_ADD:
      if ((int)k.iv.size() < MAX_INTERVALS) {
        k.iv.push_back(IntervalCfg()); markCfgDirty(); buildItems();
        cur = 3 + 6 * (k.iv.size() - 1);
      }
      break;
    case I_BACK: markCfgDirty(); goMain(); break;
    default: editing = !editing; break;
  }
}

#include "splash.h"

// ---------------- Публичные функции ----------------
// ---------------- Сон экрана ----------------
// Через cfg.sleepSec секунд без действий экран гаснет (чёрный кадр + подсветка выкл, если задан cfg.blPin).
// Первое действие энкодером только будит экран и не меняет настройки.
static bool scrAsleep = false;
static int  blCur = -2;               // какой пин подсветки сейчас настроен (-2 = ещё не применялось)

static void blApply() {
  if (blCur == cfg.blPin) return;
  if (blCur >= 0) pinMode(blCur, INPUT);
  blCur = cfg.blPin;
  if (blCur >= 0) { digitalWrite(blCur, scrAsleep ? LOW : HIGH); pinMode(blCur, OUTPUT); }
}
static void screenSleep() {
  if (scrAsleep) return;
  if (scr != S_MAIN) { markCfgDirty(); goMain(); }
  tft.fillScreen(TFT_BLACK);
  if (blCur >= 0) digitalWrite(blCur, LOW);
  scrAsleep = true;
}
static void screenWake() {
  if (!scrAsleep) return;
  scrAsleep = false;
  fullRedraw = true;
  if (blCur >= 0) digitalWrite(blCur, HIGH);
  lastInput = millis();
}

static void uiBegin() {
  pinMode(PIN_ENC_A, INPUT_PULLUP);
  pinMode(PIN_ENC_B, INPUT_PULLUP);
  pinMode(PIN_ENC_SW, INPUT_PULLUP);
  delay(500);                       // даём питанию экрана устояться (иначе часть команд инициализации теряется)
  blApply();                        // подсветка включена с самого начала (если пин задан)
  tft.init();
  delay(200);
  // Принудительно: 16 бит на пиксель (COLMOD), выход из сна и включение дисплея.
  // Без этого часть клонов остаётся в 18-битном режиме: картинка сжата, цвета и края битые.
  tft.writecommand(0x3A); tft.writedata(0x55);
  tft.writecommand(0x11); delay(120);
  tft.writecommand(0x29); delay(50);
  tft.setRotation(UI_ROTATION);
  Serial.printf("TFT: %dx%d\n", tft.width(), tft.height());   // ожидаем 320x240
  tft.fillScreen(C_BG);
  u8.begin(tft);
  u8.setFontMode(1);                // прозрачный фон
  u8.setFontDirection(0);
  drawSplash();                     // загрузочный экран (src/splash.h)
  delay(SPLASH_MS);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_A), encISR, CHANGE);
  attachInterrupt(digitalPinToInterrupt(PIN_ENC_B), encISR, CHANGE);
  lastInput = millis();
}

static void uiUpdate() {
  int8_t e;
  noInterrupts(); e = encDelta; encDelta = 0; interrupts();
  int d = ENC_INVERT ? -e : e;
  int b = btnPoll();
  blApply();
  if (scrAsleep) {
    if (d || b || cfg.sleepSec == 0) { screenWake(); d = 0; b = 0; }   // первое действие только будит
    else return;
  }
  if (d || b) lastInput = millis();
  if (d) handleRotate(d);
  if (b) handleClick(b);
  if (cfg.sleepSec > 0 && millis() - lastInput > (uint32_t)cfg.sleepSec * 1000UL) { screenSleep(); return; }

  if (scr != S_MAIN && millis() - lastInput > 60000UL) { markCfgDirty(); goMain(); }
  if (cst.size() != cfg.circuits.size()) return;   // конфиг только что менялся, ждём ctlSync

  if (fullRedraw) { tft.fillScreen(C_BG); resetSigs(); fullRedraw = false; }
  static uint32_t lastDraw = 0;
  if (!d && !b && millis() - lastDraw < 250) return;
  lastDraw = millis();
  if (confirmOn) { drawConfirm(); return; }
  switch (scr) {
    case S_MAIN: drawMain(); break;
    case S_EDIT: drawEdit(); break;
    case S_INFO: drawInfo(); break;
    case S_LOG:  drawLog(); break;
    case S_SET:  drawSet(); break;
  }
}
