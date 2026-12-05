// Embedded air quality monitor: ESP32 + ENS160 + AHT21 + SSD1306 OLED
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_AHTX0.h>
#include "ScioSense_ENS160.h"

#define LED_PIN 2            // onboard LED (also wire external LED here via resistor if needed)
#define SAMPLE_MS 5000UL     // measurement period
#define WARMUP_MS 180000UL   // ENS160 warm-up

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
Adafruit_AHTX0 aht;
ScioSense_ENS160 ens(ENS160_I2CADDR_1);  // address 0x53

int level = 0;               // 0 good, 1 ok, 2 ventilate, 3 bad, -1 warmup
unsigned long lastSample = 0;
unsigned long lastBlink = 0;
bool ledOn = false;

int classify(int eco2) {
  if (eco2 < 800) return 0;
  if (eco2 < 1200) return 1;
  if (eco2 < 2000) return 2;
  return 3;
}

const char* levelName(int l) {
  switch (l) {
    case 0: return "GOOD";
    case 1: return "OK";
    case 2: return "VENTILATE";
    case 3: return "BAD AIR!";
    default: return "WARMUP";
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_PIN, OUTPUT);
  Wire.begin(21, 22);
  if (!oled.begin(SSD1306_SWITCHCAPVCC, 0x3C)) Serial.println("OLED fail");
  if (!aht.begin()) Serial.println("AHT fail");
  if (!ens.begin()) Serial.println("ENS fail");
  else ens.setMode(ENS160_OPMODE_STD);
  oled.clearDisplay();
  oled.setTextColor(SSD1306_WHITE);
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.println("Air monitor");
  oled.println("Starting...");
  oled.display();
  Serial.println("ms,eco2,tvoc,aqi,temp,rh,level");
}

void loop() {
  unsigned long now = millis();

  if (now - lastSample >= SAMPLE_MS) {
    lastSample = now;
    sensors_event_t hum, temp;
    aht.getEvent(&hum, &temp);
    if (ens.available()) {
      ens.measure(true);
    }
    int eco2 = ens.geteCO2();
    int tvoc = ens.getTVOC();
    int aqi = ens.getAQI();
    float t = temp.temperature;
    float rh = hum.relative_humidity;

    level = (now < WARMUP_MS) ? -1 : classify(eco2);

    Serial.print(now); Serial.print(',');
    Serial.print(eco2); Serial.print(',');
    Serial.print(tvoc); Serial.print(',');
    Serial.print(aqi); Serial.print(',');
    Serial.print(t, 1); Serial.print(',');
    Serial.print(rh, 1); Serial.print(',');
    Serial.println(level);

    oled.clearDisplay();
    oled.setTextSize(1);
    oled.setCursor(0, 0);
    oled.print("eCO2 ppm");
    oled.setTextSize(2);
    oled.setCursor(0, 11);
    oled.print(eco2);
    oled.setTextSize(1);
    oled.setCursor(0, 30);
    oled.print("TVOC ");
    oled.print(tvoc);
    oled.print(" ppb");
    oled.setCursor(0, 42);
    oled.print(t, 1);
    oled.print(" C  ");
    oled.print(rh, 0);
    oled.print(" %");
    oled.setCursor(0, 54);
    oled.print("Air: ");
    oled.print(levelName(level));
    oled.display();
  }

  // LED: off = good/ok/warmup, steady = ventilate, fast blink = bad
  if (level == 3) {
    if (now - lastBlink >= 250) {
      lastBlink = now;
      ledOn = !ledOn;
      digitalWrite(LED_PIN, ledOn);
    }
  } else {
    digitalWrite(LED_PIN, level == 2 ? HIGH : LOW);
  }
}
