#include <Adafruit_NeoPixel.h>
#include <M5Unified.h>
#include <esp_partition.h>

constexpr uint16_t kPixelCount = 140;
constexpr uint8_t kDataPin = 2;  // Port A yellow wire (SDA).
constexpr uint8_t kBrightness = 12;  // Out of 255.
constexpr uint32_t kStepIntervalMs = 25;
constexpr uint8_t kMusicChannel = 0;
constexpr uint32_t kSongSampleRate = 24000;
constexpr size_t kWavHeaderSize = 44;
constexpr int kButtonTop = 178;
constexpr int kButtonHeight = 48;
constexpr int kButtonWidth = 138;
constexpr int kPlayLeft = 16;
constexpr int kReplayLeft = 166;

Adafruit_NeoPixel pixels(kPixelCount, kDataPin, NEO_GRB + NEO_KHZ800);
bool filling = false;
uint16_t nextPixel = 0;
uint32_t lastStepAt = 0;
const int16_t *songSamples = nullptr;
size_t songSampleCount = 0;
esp_partition_mmap_handle_t songMapping;
bool playing = false;

uint32_t wavUint32(const uint8_t *bytes) {
  return uint32_t(bytes[0]) | (uint32_t(bytes[1]) << 8) |
         (uint32_t(bytes[2]) << 16) | (uint32_t(bytes[3]) << 24);
}

void loadSong() {
  const auto *partition = esp_partition_find_first(
      ESP_PARTITION_TYPE_DATA, static_cast<esp_partition_subtype_t>(0x40), "song");
  uint8_t wav[kWavHeaderSize];
  if (!partition || partition->size < sizeof(wav) ||
      esp_partition_read(partition, 0, wav, sizeof(wav)) != ESP_OK) {
    return;
  }
  const uint32_t sampleBytes = wavUint32(wav + 40);
  if (memcmp(wav, "RIFF", 4) == 0 && memcmp(wav + 8, "WAVEfmt ", 8) == 0 &&
      wavUint32(wav + 16) == 16 && wavUint32(wav + 20) == 0x00010001 &&
      wavUint32(wav + 24) == kSongSampleRate && wavUint32(wav + 32) == 0x00100002 &&
      memcmp(wav + 36, "data", 4) == 0 && sampleBytes > 0 && sampleBytes % 2 == 0 &&
      sampleBytes <= partition->size - kWavHeaderSize) {
    const void *mapped = nullptr;
    const auto result = esp_partition_mmap(partition, 0, kWavHeaderSize + sampleBytes,
                                           ESP_PARTITION_MMAP_DATA, &mapped, &songMapping);
    if (result == ESP_OK) {
      const auto *data = static_cast<const uint8_t *>(mapped) + kWavHeaderSize;
      songSamples = reinterpret_cast<const int16_t *>(data);
      songSampleCount = sampleBytes / sizeof(int16_t);
    } else {
      Serial.printf("Could not map song: %s\n", esp_err_to_name(result));
    }
  }
}

void drawMusicControls() {
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setTextSize(1);
  M5.Display.setTextColor(TFT_WHITE);
  M5.Display.fillRoundRect(kPlayLeft, kButtonTop, kButtonWidth, kButtonHeight, 7,
                           playing ? TFT_MAROON : TFT_DARKGREEN);
  M5.Display.fillRoundRect(kReplayLeft, kButtonTop, kButtonWidth, kButtonHeight, 7,
                           TFT_NAVY);
  const int centerY = kButtonTop + kButtonHeight / 2;
  M5.Display.drawString(playing ? "停止" : "再生", kPlayLeft + kButtonWidth / 2, centerY);
  M5.Display.drawString("リプレイ", kReplayLeft + kButtonWidth / 2, centerY);
  M5.Display.setFont(&fonts::Font0);
  M5.Display.setTextSize(2);
}

void startSong() {
  playing = songSamples && M5.Speaker.begin() && M5.Speaker.playRaw(songSamples, songSampleCount,
      kSongSampleRate, false, 1, kMusicChannel, true);
  drawMusicControls();
  Serial.println(playing ? "Song playing from start" : "Song unavailable");
}

void stopSong() {
  M5.Speaker.stop(kMusicChannel);
  playing = false;
  drawMusicControls();
  Serial.println("Song stopped");
}

void showStatus(const char *status) {
  M5.Display.fillRect(0, 124, M5.Display.width(), 50, TFT_BLACK);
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
  M5.Speaker.setVolume(96);
  loadSong();
  pixels.begin();
  pixels.setBrightness(kBrightness);
  pixels.clear();
  pixels.show();

  M5.Display.setRotation(1);
  M5.Display.fillScreen(TFT_BLACK);
  M5.Display.setTextDatum(textdatum_t::middle_center);
  M5.Display.setTextColor(TFT_CYAN);
  M5.Display.setTextSize(3);
  M5.Display.drawString("Tetock-chan", M5.Display.width() / 2, 32);
  M5.Display.setTextSize(2);
  M5.Display.drawString("CoreS3 | 140 LEDs", M5.Display.width() / 2, 68);
  M5.Display.setFont(&fonts::lgfxJapanGothic_16);
  M5.Display.setTextSize(1);
  M5.Display.drawString("無限ループのうた", M5.Display.width() / 2, 107);
  drawMusicControls();
  showStatus("Tap background for LEDs");
}

void loop() {
  M5.update();
  const uint32_t now = millis();

  // USB serial input exercises the same animation during bench testing.
  const int command = Serial.read();
  if (M5.Touch.getCount() > 0 && M5.Touch.getDetail().wasPressed()) {
    const auto &tap = M5.Touch.getDetail();
    const bool inButtonRow = tap.y >= kButtonTop && tap.y < kButtonTop + kButtonHeight;
    if (inButtonRow && tap.x >= kPlayLeft && tap.x < kPlayLeft + kButtonWidth) {
      if (playing) {
        stopSong();
      } else {
        startSong();
      }
    } else if (inButtonRow && tap.x >= kReplayLeft && tap.x < kReplayLeft + kButtonWidth) {
      startSong();
    } else {
      startRedFill(now);
    }
  }

  switch (command) {
    case 'R': startRedFill(now); break;
    case 'P':
    case 'L': startSong(); break;
    case 'S': stopSong(); break;
  }

  if (playing && !M5.Speaker.isPlaying(kMusicChannel)) {
    playing = false;
    drawMusicControls();
    Serial.println("Song complete");
  }

  if (command == '?') {
    Serial.printf("CoreS3 ready: display %dx%d, touch %s; song samples: %u\n",
                  M5.Display.width(), M5.Display.height(),
                  M5.Display.touch() ? "available" : "unavailable",
                  static_cast<unsigned>(songSampleCount));
  }

  if (filling && now - lastStepAt >= kStepIntervalMs) {
    lastStepAt = now;
    pixels.setPixelColor(nextPixel++, 255, 0, 0);
    pixels.show();
    if (nextPixel == kPixelCount) {
      filling = false;
      showStatus("Tap background for LEDs");
      Serial.println("Red fill complete (140/140)");
    }
  }
  delay(1);
}
