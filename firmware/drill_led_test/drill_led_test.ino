#include <Adafruit_NeoPixel.h>
#include <M5GFX.h>

constexpr uint16_t kPixelCount = 70;
constexpr uint8_t kDataPin = 21;  // Port A yellow wire (SDA).
constexpr uint8_t kBrightness = 12;  // Low-brightness bench test, out of 255.
constexpr uint32_t kFillIntervalMs = 25;
constexpr uint32_t kRainbowIntervalMs = 25;
constexpr uint32_t kDebounceMs = 25;

Adafruit_NeoPixel pixels(kPixelCount, kDataPin, NEO_GRB + NEO_KHZ800);

M5GFX display;

enum class Mode { Off, White, Red, Rainbow };

struct Button {
  uint8_t pin;
  Mode mode;
  bool lastReading = HIGH;
  bool stableReading = HIGH;
  uint32_t changedAt = 0;

  bool pressed(uint32_t now) {
    const bool reading = digitalRead(pin);
    if (reading != lastReading) {
      lastReading = reading;
      changedAt = now;
    }
    if (reading == stableReading || now - changedAt < kDebounceMs) {
      return false;
    }
    stableReading = reading;
    return stableReading == LOW;
  }
};

Button buttons[] = {{39, Mode::White}, {38, Mode::Red}, {37, Mode::Rainbow}};
Mode mode = Mode::Off;
uint16_t nextPixel = 0;
uint16_t rainbowHue = 0;
uint32_t lastFrameAt = 0;

void selectMode(Mode selected, uint32_t now) {
  mode = selected;
  nextPixel = 0;
  rainbowHue = 0;
  lastFrameAt = now - kFillIntervalMs;
  pixels.clear();
  pixels.show();

  switch (mode) {
    case Mode::White: Serial.println("A: white fill"); break;
    case Mode::Red: Serial.println("B: red fill"); break;
    case Mode::Rainbow: Serial.println("C: rotating rainbow"); break;
    case Mode::Off: Serial.println("OFF"); break;
  }
}

void setup() {
  Serial.begin(115200);
  if (display.init()) {
    display.setRotation(1);
    display.fillScreen(TFT_BLACK);
    display.setTextColor(TFT_CYAN);
    display.setTextSize(3);
    display.setCursor(24, 24);
    display.println("Tetock-chan");
    display.setTextColor(TFT_WHITE);
    display.setTextSize(2);
    display.setCursor(24, 72);
    display.println("Drill LED test ready");
    display.setCursor(24, 122);
    display.print("A  White");
    display.setCursor(24, 154);
    display.print("B  Red");
    display.setCursor(24, 186);
    display.print("C  Rainbow");
    Serial.println("Display initialized");
  } else {
    Serial.println("Display initialization failed");
  }

  for (auto &button : buttons) {
    pinMode(button.pin, INPUT);
  }
  pixels.begin();
  pixels.setBrightness(kBrightness);
  selectMode(Mode::Off, millis());
  Serial.println("Tetock-chan drill LED test ready (70 pixels)");
}

void loop() {
  const uint32_t now = millis();
  for (auto &button : buttons) {
    if (button.pressed(now)) {
      selectMode(button.mode, now);
    }
  }

  // The USB serial monitor can also exercise the same modes.
  switch (Serial.read()) {
    case 'A': selectMode(Mode::White, now); break;
    case 'B': selectMode(Mode::Red, now); break;
    case 'C': selectMode(Mode::Rainbow, now); break;
    case '0': selectMode(Mode::Off, now); break;
  }

  switch (mode) {
    case Mode::Off:
      break;
    case Mode::White:
    case Mode::Red:
      if (nextPixel < kPixelCount && now - lastFrameAt >= kFillIntervalMs) {
        lastFrameAt = now;
        const uint8_t greenBlue = mode == Mode::White ? 255 : 0;
        pixels.setPixelColor(nextPixel++, 255, greenBlue, greenBlue);
        pixels.show();
        if (nextPixel == kPixelCount) {
          Serial.println("Fill complete (70/70)");
        }
      }
      break;
    case Mode::Rainbow:
      if (now - lastFrameAt >= kRainbowIntervalMs) {
        lastFrameAt = now;
        pixels.rainbow(rainbowHue);
        pixels.show();
        rainbowHue -= 384;  // Move the gradient toward the end of the strip.
      }
      break;
  }
  delay(1);
}
