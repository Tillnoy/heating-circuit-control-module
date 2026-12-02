// Тест датчиков DS18B20: проверяет линии D4, D13, D19 (можно изменить в PINS).
// Результат — на экране и в Serial Monitor (115200). Обновление каждые ~3 с.
#include <TFT_eSPI.h>
#include <OneWire.h>
#include <DallasTemperature.h>

TFT_eSPI tft;
const uint8_t PINS[] = {4, 13, 19};

void setup() {
  Serial.begin(115200);
  delay(500);
  tft.init();
  delay(200);
  tft.writecommand(0x3A); tft.writedata(0x55);
  tft.writecommand(0x11); delay(120);
  tft.writecommand(0x29); delay(50);
  tft.setRotation(1);
  tft.fillScreen(TFT_BLACK);
  tft.setTextFont(2);
}

static String addrStr(const uint8_t* a) {
  char b[17];
  for (int i = 0; i < 8; i++) sprintf(b + 2 * i, "%02X", a[i]);
  return String(b);
}

void loop() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE);
  int y = 4;
  tft.setCursor(4, y); tft.print("DS18B20 test"); y += 20;
  for (uint8_t pin : PINS) {
    pinMode(pin, INPUT);
    delay(5);
    int idle = digitalRead(pin);            // с подтяжкой 4.7к должно быть HIGH
    OneWire ow(pin);
    bool presence = ow.reset();             // датчик отвечает импульсом присутствия
    DallasTemperature dt(&ow);
    dt.begin();
    int n = dt.getDeviceCount();
    String head = "GPIO" + String(pin) + ": idle=" + (idle ? "HIGH" : "LOW") + " presence=" + (presence ? "YES" : "NO") + " dev=" + String(n);
    Serial.println(head);
    tft.setTextColor(n > 0 ? TFT_GREEN : TFT_RED);
    tft.setCursor(4, y); tft.print(head); y += 18;
    if (n > 0) {
      dt.requestTemperatures();
      for (int i = 0; i < n; i++) {
        uint8_t a[8];
        if (!dt.getAddress(a, i)) continue;
        float t = dt.getTempC(a);
        String line = "  " + addrStr(a) + "  " + String(t, 1) + " C";
        Serial.println(line);
        tft.setTextColor(TFT_WHITE);
        tft.setCursor(4, y); tft.print(line); y += 18;
      }
    } else if (!idle) {
      String hint = "  line LOW: no 4.7k to 3V3 or short to GND";
      Serial.println(hint);
      tft.setTextColor(TFT_YELLOW);
      tft.setCursor(4, y); tft.print(hint); y += 18;
    } else {
      tft.setTextColor(TFT_YELLOW);
      tft.setCursor(4, y); tft.print("  no sensor: check DATA wire / power"); y += 18;
    }
    y += 6;
  }
  delay(3000);
}
