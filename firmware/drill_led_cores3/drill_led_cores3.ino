#include <Adafruit_NeoPixel.h>
#include <M5Unified.h>

constexpr uint16_t kPixelCount = 140;
constexpr uint8_t kDataPin = 2;  // Port A yellow wire (SDA).
constexpr uint8_t kBrightness = 12;  // Out of 255.
constexpr uint32_t kStepIntervalMs = 25;

Adafruit_NeoPixel pixels(kPixelCount, kDataPin, NEO_GRB + NEO_KHZ800);
bool wasTouching = false;
bool filling = false;
uint16_t nextPixel = 0;
uint32_t lastStepAt = 0;

void showStatus(const char *status) {
  M5.Display.fillRect(0, 124, M5.Display.width(), 56, TFT_BLACK);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.drawString(status, M5.Display.width() / 2, 152);
}

void startRedFill(uint32_t now) {
  pixels.clear();
  pixels.show();
  nextPixel = 0;
  lastStepAt = now - kStepIntervalMs;
  filling = true;
  showStatus("Lighting LEDs...");
  Serial.println("Red fill started");
}

void setup() {
  Serial.begin(115200);
  M5.begin();
  pixels.begin();
  pixels.setBrightness(kBrightness);
  pixels.clear();
  pixels.show();

  M5.Display.setRotation(1);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextDatum(textdatum_t::middle_center);
  M5.Display.setTextColor(TFT_CYAN);
  M5.Display.setTextSize(3);
  M5.Display.drawString("Tetock-chan", M5.Display.width() / 2, 44);
  M5.Display.setTextSize(2);
  M5.Display.drawString("CoreS3 | 140 LEDs", M5.Display.width() / 2, 88);
  showStatus("Tap anywhere to start");
}

void loop() {
  M5.update();
  const uint32_t now = millis();
  const bool touching = M5.Touch.getCount() > 0;

  // USB serial input exercises the same animation during bench testing.
  const int command = Serial.read();
  if ((touching && !wasTouching) || command == 'R') {
    startRedFill(now);
  }
  wasTouching = touching;

  if (command == '?') {
    Serial.printf("CoreS3 ready: display %dx%d, touch %s\n",
                  M5.Display.width(), M5.Display.height(),
                  M5.Display.touch() ? "available" : "unavailable");
  }

  if (filling && now - lastStepAt >= kStepIntervalMs) {
    lastStepAt = now;
    pixels.setPixelColor(nextPixel++, 255, 0, 0);
    pixels.show();
    if (nextPixel == kPixelCount) {
      filling = false;
      showStatus("Tap to replay");
      Serial.println("Red fill complete (140/140)");
    }
  }
  delay(1);
}
