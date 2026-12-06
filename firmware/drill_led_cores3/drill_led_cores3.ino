#include <Adafruit_NeoPixel.h>
#include <M5StackChan.h>
#include <esp_partition.h>

#include "TetoFace.h"

constexpr uint16_t kPixelCount = 140;
constexpr uint8_t kDataPin = 2;  // Port A yellow wire (SDA).
constexpr uint8_t kBrightness = 12;  // Out of 255.
constexpr uint32_t kStepIntervalMs = 25;
constexpr uint8_t kMusicChannel = 0;
constexpr uint32_t kSongSampleRate = 24000;
constexpr size_t kWavHeaderSize = 44;
constexpr uint32_t kExpressionIntervalMs = 5000;
constexpr uint32_t kHeadTurnIntervalMs = 1000;
constexpr int kUpwardPitch = 100;  // Motion angles are in tenths of a degree.
constexpr int kHeadTurn = 80;
constexpr int kHeadSpeed = 350;

TetoFace face;
uint32_t lastExpressionAt = 0;
Adafruit_NeoPixel pixels(kPixelCount, kDataPin, NEO_GRB + NEO_KHZ800);
bool filling = false;
uint16_t nextPixel = 0;
uint32_t lastStepAt = 0;
const int16_t *songSamples = nullptr;
size_t songSampleCount = 0;
esp_partition_mmap_handle_t songMapping;
bool playing = false;
uint32_t lastHeadTurnAt = 0;
int headYawTarget = 0;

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

void setPlaying(bool active) {
  if (playing != active) {
    playing = active;
    const uint32_t now = millis();
    face.setMusicPlaying(active, now);
    if (active) {
      lastHeadTurnAt = now;
    } else {
      headYawTarget = 0;
      M5StackChan.Motion.move(headYawTarget, kUpwardPitch, kHeadSpeed);
      lastExpressionAt = millis();
    }
  }
}

void startSong() {
  setPlaying(songSamples && M5.Speaker.begin() && M5.Speaker.playRaw(songSamples,
      songSampleCount, kSongSampleRate, false, 1, kMusicChannel, true));
  Serial.println(playing ? "Song playing from start" : "Song unavailable");
}

void stopSong() {
  M5.Speaker.stop(kMusicChannel);
  setPlaying(false);
  Serial.println("Song stopped");
}

void startRedFill(uint32_t now) {
  pixels.clear();
  pixels.show();
  nextPixel = 0;
  lastStepAt = now - kStepIntervalMs;
  filling = true;
  Serial.println("Red fill started");
}

void setup() {
  Serial.begin(115200);
  M5StackChan.begin();
  M5StackChan.Motion.setAutoTorqueReleaseEnabled(false);
  M5StackChan.Motion.setTorqueEnabled(true);
  M5StackChan.Motion.move(0, kUpwardPitch, kHeadSpeed);
  M5.Speaker.setVolume(96);
  loadSong();
  pixels.begin();
  pixels.setBrightness(kBrightness);
  pixels.clear();
  pixels.show();

  M5.Display.setRotation(1);
  face.begin();
  lastExpressionAt = millis();
}

void loop() {
  M5.update();
  const uint32_t now = millis();

  // USB serial input exercises the same animation during bench testing.
  const int command = Serial.read();
  if (M5.Touch.getCount() > 0 && M5.Touch.getDetail().wasPressed()) {
    const auto &tap = M5.Touch.getDetail();
    if (face.isHair(tap.x, tap.y)) {
      if (playing) {
        stopSong();
      } else {
        startSong();
      }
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
    setPlaying(false);
    Serial.println("Song complete");
  }

  if (command == 'M') {
    const auto angles = M5StackChan.Motion.getCurrentAngles();
    Serial.printf("Head yaw: %d; pitch: %d; yaw target: %d\n",
                  angles.x, angles.y, headYawTarget);
  }

  if (command == '?') {
    Serial.printf("CoreS3 ready: display %dx%d, touch %s; song samples: %u; face: %u; gaze: %d,%d; note: %u\n",
                  M5.Display.width(), M5.Display.height(),
                  M5.Display.touch() ? "available" : "unavailable",
                  static_cast<unsigned>(songSampleCount), face.expression(),
                  face.gazeX(), face.gazeY(), face.noteFrame());
  }

  if (filling && now - lastStepAt >= kStepIntervalMs) {
    lastStepAt = now;
    pixels.setPixelColor(nextPixel++, 255, 0, 0);
    pixels.show();
    if (nextPixel == kPixelCount) {
      filling = false;
      Serial.println("Red fill complete (140/140)");
    }
  }
  const uint32_t faceNow = millis();
  if (playing) {
    face.updateMusicNote(faceNow);
    if (faceNow - lastHeadTurnAt >= kHeadTurnIntervalMs) {
      lastHeadTurnAt = faceNow;
      headYawTarget = headYawTarget > 0 ? -kHeadTurn : kHeadTurn;
      M5StackChan.Motion.moveYaw(headYawTarget, kHeadSpeed);
    }
  } else {
    if (faceNow - lastExpressionAt >= kExpressionIntervalMs) {
      face.changeExpression();
      lastExpressionAt = millis();
    }
    face.updateGaze(faceNow);
  }
  delay(1);
}
