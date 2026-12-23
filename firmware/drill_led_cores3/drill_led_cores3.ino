#include <Adafruit_NeoPixel.h>
#include <M5StackChan.h>
#include <esp_partition.h>
#include <esp_random.h>
#include <esp_heap_caps.h>
#include <WiFi.h>
#include <ESPmDNS.h>
#include <Preferences.h>

#include "TetoFace.h"

constexpr uint16_t kPixelCount = 140;
constexpr uint8_t kDataPin = 2;  // Port A yellow wire (SDA).
constexpr uint8_t kBrightness = 12;  // Out of 255.
constexpr uint32_t kStepIntervalMs = 25;
constexpr uint8_t kMusicChannel = 0;
constexpr uint8_t kVoiceChannel = 1;
constexpr uint8_t kCueChannel = 2;
constexpr uint8_t kCueVolume = 64;
constexpr uint32_t kBatteryIntervalMs = 2000;
constexpr size_t kMaxSubtitleBytes = 512;
constexpr uint32_t kSubtitleClearDelayMs = 3000;
constexpr uint32_t kVoiceSampleRate = 16000;
constexpr size_t kVoiceChunkSize = 128;
constexpr size_t kStreamBlockBytes = 8192;
constexpr size_t kStreamBufferCount = 3;
constexpr size_t kWifiTokenLength = 32;
constexpr uint16_t kVoicePort = 8765;
constexpr uint32_t kMaxVoiceBytes = kVoiceSampleRate * sizeof(int16_t) * 10;
constexpr uint32_t kSongSampleRate = 24000;
constexpr size_t kWavHeaderSize = 44;
constexpr uint32_t kExpressionIntervalMs = 5000;
constexpr uint32_t kHeadTurnIntervalMs = 1000;
constexpr int kUpwardPitch = 100;  // Motion angles are in tenths of a degree.
constexpr int kHeadTurn = 80;
constexpr int kHeadSpeed = 350;
constexpr int kIdleYawLimit = 120;
constexpr int kIdlePitchMin = 70;
constexpr int kIdlePitchMax = 170;
constexpr uint32_t kIdleHeadMinMs = 5000;
constexpr uint32_t kIdleHeadMaxMs = 10000;

TetoFace face;
uint32_t lastExpressionAt = 0;
uint32_t lastBatteryAt = 0;
uint32_t subtitleClearAt = 0;
bool subtitleClearPending = false;
Adafruit_NeoPixel pixels(kPixelCount, kDataPin, NEO_GRB + NEO_KHZ800);
bool filling = false;
uint16_t nextPixel = 0;
uint32_t lastStepAt = 0;
const int16_t *songSamples = nullptr;
size_t songSampleCount = 0;
esp_partition_mmap_handle_t songMapping;
bool playing = false;
int16_t *voiceSamples = nullptr;
WiFiServer voiceServer(kVoicePort);
WiFiClient voiceClient;
String wifiToken;
bool wifiListening = false;
uint32_t lastHeadTurnAt = 0;
int headYawTarget = 0;
int headPitchTarget = kUpwardPitch;
uint32_t idleHeadIntervalMs = kIdleHeadMinMs;
uint8_t wakePhase = 0;
uint32_t wakePhaseAt = 0;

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

void moveHead(int yaw, int pitch, int speed = kHeadSpeed) {
  headYawTarget = yaw;
  headPitchTarget = pitch;
  M5StackChan.Motion.move(yaw, pitch, speed);
}

void scheduleIdleHeadTurn() {
  lastHeadTurnAt = millis();
  idleHeadIntervalMs = kIdleHeadMinMs +
                       esp_random() % (kIdleHeadMaxMs - kIdleHeadMinMs + 1);
}

void updateIdleHead(uint32_t now) {
  if (now - lastHeadTurnAt < idleHeadIntervalMs) {
    return;
  }
  int yaw = static_cast<int>(esp_random() % (2 * kIdleYawLimit + 1)) - kIdleYawLimit;
  // Avoid choosing nearly the same yaw on consecutive idle turns.
  if (abs(yaw - headYawTarget) < 40) {
    yaw += headYawTarget > 0 ? -80 : 80;
  }
  const int pitch = kIdlePitchMin +
                    static_cast<int>(esp_random() % (kIdlePitchMax - kIdlePitchMin + 1));
  moveHead(yaw, pitch);
  scheduleIdleHeadTurn();
}

void playRecordingCue(bool started) {
  if (!M5.Speaker.begin()) return;
  M5.Speaker.setChannelVolume(kCueChannel, kCueVolume);
  const float first = started ? 440.0f : 587.33f;
  const float second = started ? 587.33f : 440.0f;
  M5.Speaker.tone(first, 65, kCueChannel, true);
  M5.Speaker.tone(second, 95, kCueChannel, false);
}

void updateBatteryStatus() {
  int percent = M5.Power.getBatteryLevel();
  bool charging = M5.Power.isCharging() == m5::Power_Class::is_charging;
  face.setBatteryStatus(percent, charging);
  lastBatteryAt = millis();
}

void showSubtitle(const String &text) {
  subtitleClearPending = false;
  face.setSubtitle(text);
}

void startWakeReaction() {
  showSubtitle("聞き取り中…");
  playRecordingCue(true);
  wakePhase = 1;
  wakePhaseAt = millis();
  moveHead(0, 240, 700);
  Serial.println("WAKE OK");
}

void updateWakeReaction(uint32_t now) {
  const uint32_t elapsed = now - wakePhaseAt;
  if (wakePhase == 1 && elapsed >= 320) {
    moveHead(-160, 240, 700);
  } else if (wakePhase == 2 && elapsed >= 450) {
    moveHead(160, 240, 700);
  } else if (wakePhase == 3 && elapsed >= 550) {
    moveHead(0, 240, 700);
  } else if (wakePhase == 4 && elapsed >= 1500) {
    wakePhase = 0;
    moveHead(0, kUpwardPitch);
    scheduleIdleHeadTurn();
    return;
  } else {
    return;
  }
  ++wakePhase;
  wakePhaseAt = now;
}

void setPlaying(bool active) {
  if (playing != active) {
    playing = active;
    const uint32_t now = millis();
    face.setMusicPlaying(active, now);
    moveHead(0, kUpwardPitch);
    if (active) {
      lastHeadTurnAt = millis();
    } else {
      scheduleIdleHeadTurn();
      lastExpressionAt = millis();
    }
  }
}

bool allocateVoice(uint32_t byteCount, Print &reply) {
  if (byteCount == 0 || byteCount > kMaxVoiceBytes || byteCount % sizeof(int16_t)) {
    reply.println("VOICE ERROR invalid length");
    return false;
  }
  voiceSamples = static_cast<int16_t *>(heap_caps_malloc(
      byteCount, MALLOC_CAP_SPIRAM | MALLOC_CAP_8BIT));
  if (!voiceSamples) voiceSamples = static_cast<int16_t *>(malloc(byteCount));
  if (!voiceSamples) {
    reply.println("VOICE ERROR insufficient memory");
    return false;
  }
  return true;
}

void releaseVoice() {
  free(voiceSamples);
  voiceSamples = nullptr;
}

bool playVoice(uint32_t byteCount, Print &reply) {
  if (!M5.Speaker.begin() ||
      !M5.Speaker.playRaw(voiceSamples, byteCount / sizeof(int16_t),
                         kVoiceSampleRate, false, 1, kVoiceChannel, true)) {
    releaseVoice();
    reply.println("VOICE ERROR speaker playback failed");
    return false;
  }
  reply.println("VOICE PLAYING");
  return true;
}

void receiveVoice() {
  if (voiceSamples || playing) {
    Serial.println("VOICE BUSY");
    return;
  }

  uint8_t lengthBytes[4];
  Serial.println("VOICE LENGTH");
  if (Serial.readBytes(lengthBytes, sizeof(lengthBytes)) != sizeof(lengthBytes)) {
    Serial.println("VOICE ERROR length timeout");
    return;
  }
  const uint32_t byteCount = wavUint32(lengthBytes);
  if (!allocateVoice(byteCount, Serial)) return;

  Serial.println("VOICE READY");
  size_t received = 0;
  auto *bytes = reinterpret_cast<uint8_t *>(voiceSamples);
  while (received < byteCount) {
    const size_t count = min(kVoiceChunkSize, size_t(byteCount - received));
    if (Serial.readBytes(bytes + received, count) != count) {
      releaseVoice();
      Serial.printf("VOICE ERROR transfer timeout at %u bytes\n", unsigned(received));
      return;
    }
    received += count;
    if (received < byteCount) Serial.println("VOICE NEXT");
  }
  playVoice(byteCount, Serial);
}

void updateAnimations() {
  const uint32_t now = millis();
  if (now - lastBatteryAt >= kBatteryIntervalMs) updateBatteryStatus();
  if (subtitleClearPending && static_cast<int32_t>(now - subtitleClearAt) >= 0) {
    showSubtitle("");
    Serial.println("SUBTITLE CLEARED");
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
  if (wakePhase) {
    updateWakeReaction(faceNow);
    if (playing) face.updateMusicNote(faceNow);
  } else if (playing) {
    face.updateMusicNote(faceNow);
    if (faceNow - lastHeadTurnAt >= kHeadTurnIntervalMs) {
      lastHeadTurnAt = faceNow;
      headYawTarget = headYawTarget > 0 ? -kHeadTurn : kHeadTurn;
      M5StackChan.Motion.moveYaw(headYawTarget, kHeadSpeed);
    }
  } else {
    updateIdleHead(faceNow);
    if (faceNow - lastExpressionAt >= kExpressionIntervalMs) {
      face.changeExpression();
      lastExpressionAt = millis();
    }
  }
  face.updateGaze(faceNow);
}

void receiveVoiceStream(Stream &source, bool usb) {
  if (voiceSamples || playing) {
    source.println("VOICE BUSY");
    return;
  }

  auto *buffers = static_cast<int16_t *>(malloc(kStreamBlockBytes * kStreamBufferCount));
  if (!buffers || !M5.Speaker.begin()) {
    free(buffers);
    source.println("VOICE ERROR stream allocation or speaker failed");
    return;
  }

  source.println("STREAM READY");
  size_t blockIndex = 0;
  bool success = true;
  while (true) {
    uint8_t header[4];
    if (source.readBytes(header, sizeof(header)) != sizeof(header)) {
      success = false;
      break;
    }
    const uint32_t byteCount = wavUint32(header);
    if (byteCount == 0) break;
    if (byteCount > kStreamBlockBytes || byteCount % sizeof(int16_t)) {
      success = false;
      break;
    }

    // The speaker can reference two queued waveforms. A third buffer is
    // always available for receiving the next block while those play.
    while (M5.Speaker.isPlaying(kVoiceChannel) >= kStreamBufferCount - 1) {
      M5.update();
      updateAnimations();
      delay(1);
    }
    int16_t *block = buffers + (blockIndex % kStreamBufferCount) *
        (kStreamBlockBytes / sizeof(int16_t));
    source.println("STREAM BLOCK");
    size_t received = 0;
    auto *bytes = reinterpret_cast<uint8_t *>(block);
    while (received < byteCount) {
      const size_t count = usb ? min(kVoiceChunkSize, size_t(byteCount - received))
                              : size_t(byteCount - received);
      if (source.readBytes(bytes + received, count) != count) {
        success = false;
        break;
      }
      received += count;
      if (usb && received < byteCount) source.println("STREAM NEXT");
    }
    if (!success || !M5.Speaker.playRaw(block, byteCount / sizeof(int16_t),
        kVoiceSampleRate, false, 1, kVoiceChannel, false)) {
      success = false;
      break;
    }
    ++blockIndex;
    source.println("STREAM QUEUED");
  }

  // Keep all three buffers alive until the speaker releases them.
  while (M5.Speaker.isPlaying(kVoiceChannel)) {
    M5.update();
    updateAnimations();
    delay(1);
  }
  free(buffers);
  source.println(success ? "STREAM COMPLETE" : "VOICE ERROR stream interrupted");
}

void receiveSubtitle(Stream &source, bool usb) {
  uint8_t header[2];
  source.println("SUBTITLE LENGTH");
  if (source.readBytes(header, sizeof(header)) != sizeof(header)) {
    source.println("ACTION ERROR subtitle length timeout");
    return;
  }
  const size_t length = size_t(header[0]) | (size_t(header[1]) << 8);
  if (length > kMaxSubtitleBytes) {
    source.println("ACTION ERROR subtitle too long");
    return;
  }
  char text[kMaxSubtitleBytes + 1] = {};
  source.println("SUBTITLE READY");
  size_t received = 0;
  while (received < length) {
    const size_t count = usb ? min(kVoiceChunkSize, length - received) : length - received;
    if (source.readBytes(text + received, count) != count) {
      source.println("ACTION ERROR subtitle transfer timeout");
      return;
    }
    received += count;
    if (usb && received < length) source.println("SUBTITLE NEXT");
  }
  showSubtitle(String(text));
  source.println("SUBTITLE OK");
}

void startWifi() {
  Preferences preferences;
  if (!preferences.begin("tetock-wifi", true)) return;
  const String ssid = preferences.getString("ssid");
  const String password = preferences.getString("password");
  wifiToken = preferences.getString("token");
  preferences.end();
  if (ssid.isEmpty() || wifiToken.length() != kWifiTokenLength) return;

  WiFi.mode(WIFI_STA);
  WiFi.persistent(false);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid.c_str(), password.c_str());
}

void configureWifi() {
  if (voiceSamples || playing) {
    Serial.println("WIFI BUSY");
    return;
  }
  Serial.println("WIFI LENGTH");
  uint8_t lengths[2];
  if (Serial.readBytes(lengths, sizeof(lengths)) != sizeof(lengths) ||
      lengths[0] == 0 || lengths[0] > 32 || lengths[1] > 63) {
    Serial.println("WIFI ERROR invalid credentials");
    return;
  }
  char ssid[33] = {};
  char password[64] = {};
  char token[kWifiTokenLength + 1] = {};
  Serial.println("WIFI READY");
  if (Serial.readBytes(ssid, lengths[0]) != lengths[0] ||
      Serial.readBytes(password, lengths[1]) != lengths[1] ||
      Serial.readBytes(token, kWifiTokenLength) != kWifiTokenLength) {
    Serial.println("WIFI ERROR transfer timeout");
    return;
  }

  Preferences preferences;
  if (!preferences.begin("tetock-wifi", false)) {
    Serial.println("WIFI ERROR storage unavailable");
    return;
  }
  const bool saved = preferences.putString("ssid", ssid) == lengths[0] &&
      preferences.putString("password", password) == lengths[1] &&
      preferences.putString("token", token) == kWifiTokenLength;
  preferences.end();
  if (!saved) {
    Serial.println("WIFI ERROR credentials could not be saved");
    return;
  }

  if (wifiListening) {
    voiceServer.stop();
    MDNS.end();
    wifiListening = false;
  }
  WiFi.disconnect();
  startWifi();
  Serial.println("WIFI SAVED");
}

void updateWifi() {
  if (WiFi.status() != WL_CONNECTED) {
    if (wifiListening) {
      voiceServer.stop();
      MDNS.end();
      wifiListening = false;
    }
    return;
  }
  if (!wifiListening) {
    voiceServer.begin();
    MDNS.begin("tetock-chan");
    wifiListening = true;
    Serial.printf("WIFI CONNECTED %s\n", WiFi.localIP().toString().c_str());
  }

  WiFiClient incoming = voiceServer.accept();
  if (!incoming) return;
  incoming.setTimeout(2000);
  char token[kWifiTokenLength];
  if (incoming.readBytes(token, sizeof(token)) != sizeof(token) ||
      memcmp(token, wifiToken.c_str(), sizeof(token)) != 0) {
    incoming.println("VOICE ERROR authentication");
    incoming.stop();
    return;
  }

  uint8_t operation;
  if (incoming.readBytes(&operation, 1) != 1) {
    incoming.println("VOICE ERROR operation timeout");
    incoming.stop();
    return;
  }
  if (operation == 'C') {
    receiveSubtitle(incoming, false);
    incoming.stop();
    return;
  }
  if (operation == 'T') {
    incoming.setTimeout(5000);
    receiveVoiceStream(incoming, false);
    incoming.stop();
    return;
  }
  if (operation != 'V') {
    runAction(operation, incoming);
    incoming.stop();
    return;
  }
  if (voiceSamples || playing) {
    incoming.println("VOICE BUSY");
    incoming.stop();
    return;
  }
  uint8_t lengthBytes[4];
  incoming.println("VOICE LENGTH");
  if (incoming.readBytes(lengthBytes, sizeof(lengthBytes)) != sizeof(lengthBytes)) {
    incoming.println("VOICE ERROR length timeout");
    incoming.stop();
    return;
  }

  const uint32_t byteCount = wavUint32(lengthBytes);
  if (!allocateVoice(byteCount, incoming)) {
    incoming.stop();
    return;
  }
  incoming.println("VOICE READY");
  if (incoming.readBytes(reinterpret_cast<uint8_t *>(voiceSamples), byteCount) != byteCount) {
    releaseVoice();
    incoming.println("VOICE ERROR transfer timeout");
    incoming.stop();
    return;
  }
  if (playVoice(byteCount, incoming)) {
    voiceClient = incoming;
  } else {
    incoming.stop();
  }
}

void updateVoice() {
  if (voiceSamples && !M5.Speaker.isPlaying(kVoiceChannel)) {
    releaseVoice();
    Serial.println("VOICE COMPLETE");
    if (voiceClient) {
      voiceClient.println("VOICE COMPLETE");
      voiceClient.stop();
    }
  }
}

void startSong() {
  if (voiceSamples) return;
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

void runAction(uint8_t operation, Print &reply) {
  switch (operation) {
    case 'A':
      startWakeReaction();
      // The reaction itself writes the serial acknowledgement.
      if (&reply != &Serial) reply.println("WAKE OK");
      return;
    case 'N':
      // Keep the reply subtitle while waiting for a response.
      subtitleClearPending = false;
      playRecordingCue(true);
      break;
    case 'E':
      showSubtitle("認識中…");
      playRecordingCue(false);
      break;
    case 'F':
      subtitleClearAt = millis() + kSubtitleClearDelayMs;
      subtitleClearPending = true;
      break;
    case 'R':
      startRedFill(millis());
      break;
    case 'D':
      filling = false;
      nextPixel = 0;
      pixels.clear();
      pixels.show();
      Serial.println("Lights off");
      break;
    case 'P':
      startSong();
      if (!playing) {
        reply.println("ACTION ERROR song unavailable or voice playing");
        return;
      }
      break;
    case 'S':
      stopSong();
      break;
    default:
      reply.println("ACTION ERROR unknown operation");
      return;
  }
  reply.println("ACTION OK");
}

void setup() {
  Serial.begin(115200);
  Serial.setTimeout(5000);
  M5StackChan.begin();
  M5StackChan.Motion.setAutoTorqueReleaseEnabled(false);
  M5StackChan.Motion.setTorqueEnabled(true);
  moveHead(0, kUpwardPitch);
  M5.Speaker.setVolume(96);
  loadSong();
  pixels.begin();
  pixels.setBrightness(kBrightness);
  pixels.clear();
  pixels.show();

  M5.Display.setRotation(1);
  face.begin();
  updateBatteryStatus();
  scheduleIdleHeadTurn();
  lastExpressionAt = millis();
  startWifi();
}

void loop() {
  M5.update();
  const uint32_t now = millis();

  // USB serial input exercises the same animation during bench testing.
  const int command = Serial.read();
  if (M5.Touch.getCount() > 0 && M5.Touch.getDetail().wasPressed()) {
    const auto &tap = M5.Touch.getDetail();
    if (face.isHair(tap.x, tap.y)) {
      startRedFill(now);
    } else if (playing) {
      stopSong();
    } else {
      startSong();
    }
  }

  switch (command) {
    case 'V': receiveVoice(); break;
    case 'T': receiveVoiceStream(Serial, true); break;
    case 'C': receiveSubtitle(Serial, true); break;
    case 'N':
    case 'E':
    case 'F': runAction(command, Serial); break;
    case 'B':
      Serial.printf("BATTERY %d%% charging=%d\n", int(M5.Power.getBatteryLevel()),
                    int(M5.Power.isCharging() == m5::Power_Class::is_charging));
      break;
    case 'A':
    case 'R':
    case 'D':
    case 'P':
    case 'S': runAction(command, Serial); break;
    case 'W': configureWifi(); break;
    case 'I':
      Serial.printf("WIFI STATUS %s\n", WiFi.status() == WL_CONNECTED
                    ? WiFi.localIP().toString().c_str() : "disconnected");
      break;
    case 'L': runAction('P', Serial); break;
  }

  updateVoice();
  updateWifi();

  if (playing && !M5.Speaker.isPlaying(kMusicChannel)) {
    setPlaying(false);
    Serial.println("Song complete");
  }

  if (command == 'M') {
    const auto angles = M5StackChan.Motion.getCurrentAngles();
    Serial.printf("Head yaw: %d; pitch: %d; yaw target: %d; pitch target: %d\n",
                  angles.x, angles.y, headYawTarget, headPitchTarget);
  }

  if (command == '?') {
    Serial.printf("CoreS3 ready: display %dx%d, touch %s; song samples: %u; face: %u; gaze: %d,%d; note: %u\n",
                  M5.Display.width(), M5.Display.height(),
                  M5.Display.touch() ? "available" : "unavailable",
                  static_cast<unsigned>(songSampleCount), face.expression(),
                  face.gazeX(), face.gazeY(), face.noteFrame());
  }

  updateAnimations();
  delay(1);
}
