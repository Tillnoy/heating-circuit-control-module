// Тест дисплея: по очереди показывает все 4 поворота библиотеки TFT_eSPI.
// Цветные квадраты в углах и белая рамка по краю экрана показывают, что реально рисуется.
// Красный = левый верхний угол, зелёный = правый верхний, синий = левый нижний, жёлтый = правый нижний.
#include <TFT_eSPI.h>
TFT_eSPI tft;

void setup() {
  Serial.begin(115200);
  delay(500);                 // даём питанию экрана устояться
  tft.init();
  delay(200);
  // Принудительно: 16 бит на пиксель (COLMOD = 0x55), выход из сна, включение дисплея
  tft.writecommand(0x3A); tft.writedata(0x55);
  tft.writecommand(0x11); delay(120);
  tft.writecommand(0x29); delay(50);
}

void loop() {
  for (int r = 0; r < 4; r++) {
    tft.setRotation(r);
    int w = tft.width(), h = tft.height();
    Serial.printf("rotation %d: %dx%d\n", r, w, h);
    tft.fillScreen(TFT_BLACK);
    tft.drawRect(0, 0, w, h, TFT_WHITE);
    tft.fillRect(1, 1, 30, 30, TFT_RED);
    tft.fillRect(w - 31, 1, 30, 30, TFT_GREEN);
    tft.fillRect(1, h - 31, 30, 30, TFT_BLUE);
    tft.fillRect(w - 31, h - 31, 30, 30, TFT_YELLOW);
    tft.drawLine(0, 0, w - 1, h - 1, TFT_CYAN);
    tft.drawLine(w - 1, 0, 0, h - 1, TFT_MAGENTA);
    tft.setTextColor(TFT_WHITE);
    tft.setTextDatum(MC_DATUM);
    tft.drawString("ROT " + String(r) + "  " + String(w) + "x" + String(h), w / 2, h / 2, 2);
    delay(6000);
  }
}
