// Embedded air quality monitor: ESP32 + ENS160 + AHT21 + SSD1306 OLED
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Adafruit_AHTX0.h>
#include "ScioSense_ENS160.h"

#define LED_PIN 2            // onboard LED
#define SAMPLE_MS 5000UL
#define WARMUP_MS 180000UL   // ENS160 warm-up
#define HYST_PPM 50
#define LOST_LIMIT 6          // 6 bad samples in a row (30 s) -> re-init sensors

Adafruit_SSD1306 oled(128, 64, &Wire, -1);
Adafruit_AHTX0 aht;
ScioSense_ENS160 ens(ENS160_I2CADDR_1);  // address 0x53

int level = 0;               // 0 good, 1 ok, 2 ventilate, 3 bad, -1 warmup / data not valid
int valid = 3;               // ENS160 validity flag: 0 ok, 1 warm-up, 2 initial start-up, 3 invalid
unsigned long lastSample = 0;
int ensLost = 0, ahtLost = 0;  // consecutive samples without a working sensor
unsigned long lastBlink = 0;
bool ledOn = false;

const int TH[3] = {800, 1200, 2000};  // lower bounds of levels 1, 2, 3

int classify(int eco2) {
  if (eco2 < TH[0]) return 0;
  if (eco2 < TH[1]) return 1;
  if (eco2 < TH[2]) return 2;
  return 3;
}

// Level with memory: rises at the threshold, falls only when eCO2 < threshold - HYST_PPM.
int updateLevel(int cur, int eco2) {
  int raw = classify(eco2);
  if (cur < 0 || raw >= cur) return raw;
  while (cur > raw && eco2 < TH[cur - 1] - HYST_PPM) cur--;
  return cur;
}

// ENS160 DATA_STATUS (0x20), datasheet v1.3, table 26: bit 7 STATAS (opmode running),
// bit 6 STATER (error), bits 3:2 validity flag. The library does not expose it, so read it directly.
// Returns -1 on I2C error.
int readStatus() {
  Wire.beginTransmission(ENS160_I2CADDR_1);
  Wire.write(ENS160_REG_DATA_STATUS);
  if (Wire.endTransmission() != 0) return -1;
  if (Wire.requestFrom(ENS160_I2CADDR_1, 1) != 1) return -1;
  return Wire.read();
}

// After a power loss ENS160 comes back in sleep mode and AHT21 uncalibrated: set them up again.
void initSensors() {
  aht.begin();
  if (ens.begin()) ens.setMode(ENS160_OPMODE_STD);
  oled.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  oled.setTextColor(SSD1306_WHITE);
}

const char* levelName(int l) {
  switch (l) {
    case 0: return "GOOD";
    case 1: return "OK";
    case 2: return "VENTILATE";
    case 3: return "BAD AIR!";
    default: return "WAIT";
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
  oled.setTextColor(SSD1306_WHITE);
  oled.clearDisplay();
  oled.setTextSize(1);
  oled.setCursor(0, 0);
  oled.println("Air monitor");
  oled.println("Starting...");
  oled.display();
  Serial.println("ms,eco2,tvoc,aqi,temp,rh,level,valid");
}

void loop() {
  unsigned long now = millis();

  if (now - lastSample >= SAMPLE_MS) {
    lastSample = now;
    sensors_event_t hum, temp;
    float t = NAN, rh = NAN;
    if (aht.getEvent(&hum, &temp)) {
      // round to 0.1 so the CSV holds exactly the values given to ENS160
      t = roundf(temp.temperature * 10.0f) / 10.0f;
      rh = roundf(hum.relative_humidity * 10.0f) / 10.0f;
    }
    bool fresh = false;
    if (ens.available()) {
      if (!isnan(t)) ens.set_envdata(t, rh);  // T/RH compensation (TEMP_IN/RH_IN)
      fresh = ens.measure(false);  // no waiting: a sleeping sensor must not hang the loop (new data every 1 s)
    }
    int eco2 = ens.geteCO2();
    int tvoc = ens.getTVOC();
    int aqi = ens.getAQI();

    int st = readStatus();
    bool ensOk = st >= 0 && (st & 0x80) && !(st & 0x40) && fresh;
    valid = ensOk ? (st >> 2) & 0x03 : 3;
    if (valid == 0 && eco2 < 400) valid = 3;  // eCO2 range starts at 400 ppm

    ensLost = ensOk ? 0 : ensLost + 1;
    ahtLost = isnan(t) ? ahtLost + 1 : 0;
    if (ensLost >= LOST_LIMIT || ahtLost >= LOST_LIMIT) {
      initSensors();
      ensLost = ahtLost = 0;
    }
    // timer kept as a backup in case the flag misbehaves
    level = (valid != 0 || now < WARMUP_MS) ? -1 : updateLevel(level, eco2);

    Serial.print(now); Serial.print(',');
    Serial.print(eco2); Serial.print(',');
    Serial.print(tvoc); Serial.print(',');
    Serial.print(aqi); Serial.print(',');
    Serial.print(t, 1); Serial.print(',');
    Serial.print(rh, 1); Serial.print(',');
    Serial.print(level); Serial.print(',');
    Serial.println(valid);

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
    if (level < 0) { oled.print(" v="); oled.print(valid); }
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
