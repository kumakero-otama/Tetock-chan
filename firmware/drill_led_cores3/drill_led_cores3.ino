#include <Adafruit_NeoPixel.h>
#include <M5Unified.h>

constexpr uint16_t kPixelCount = 140;
constexpr uint8_t kDataPin = 2;  // Port A yellow wire (SDA).
constexpr uint8_t kBrightness = 12;  // Out of 255.
constexpr uint32_t kStepIntervalMs = 25;
constexpr float kScaleHz[] = {261.63f, 293.66f, 329.63f, 349.23f,
                              392.00f, 440.00f, 493.88f, 523.25f};
constexpr size_t kNoteCount = sizeof(kScaleHz) / sizeof(kScaleHz[0]);
constexpr uint32_t kNoteDurationMs = 160;
constexpr uint32_t kNoteIntervalMs = 200;

Adafruit_NeoPixel pixels(kPixelCount, kDataPin, NEO_GRB + NEO_KHZ800);
bool wasTouching = false;
bool filling = false;
uint16_t nextPixel = 0;
uint32_t lastStepAt = 0;
size_t nextNote = kNoteCount;
uint32_t lastNoteAt = 0;
bool playingScale = false;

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

void updateScale(uint32_t now) {
  if (!playingScale || now - lastNoteAt < kNoteIntervalMs) {
    return;
  }
  if (nextNote == kNoteCount) {
    playingScale = false;
    Serial.println("Scale complete (8/8)");
    return;
  }
  if (!M5.Speaker.tone(kScaleHz[nextNote], kNoteDurationMs)) {
    playingScale = false;
    Serial.println("Speaker could not play the scale");
    return;
  }
  ++nextNote;
  lastNoteAt = now;
}

void setup() {
  Serial.begin(115200);
  M5.begin();
  M5.Speaker.setVolume(64);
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
  M5.Display.drawString("Power button: play scale", M5.Display.width() / 2, 206);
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

  if (M5.BtnPWR.wasClicked() || command == 'S') {
    nextNote = 0;
    lastNoteAt = now - kNoteIntervalMs;
    playingScale = true;
    Serial.println("Scale started");
  }
  updateScale(now);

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
