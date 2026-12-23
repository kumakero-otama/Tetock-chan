#pragma once

#include <M5Unified.h>
#include <esp_random.h>

class TetoFace {
 public:
  void begin() {
    canvas_.setColorDepth(8);
    buffered_ = canvas_.createSprite(kWidth, kHeight) != nullptr;
    draw();
    nextGazeAt_ = millis() + 1100;
  }

  bool isHair(int x, int y) const {
    return x >= 0 && x < kWidth && y >= 0 && y <= fringeAt(x);
  }

  void changeExpression() {
    // Each of the remaining three parts has a default and an alternate.
    const unsigned selected = esp_random() % 5 == 0 ? 1 + esp_random() % 7 : 0;
    if (selected != expression_) {
      expression_ = selected;
      draw();
    }
  }

  void updateGaze(uint32_t now) {
    updateSubtitle(now);
    if (static_cast<int32_t>(now - nextGazeAt_) < 0) {
      return;
    }
    if (saccadeInProgress_) {
      gaze_ = nextGaze_;
      saccadeInProgress_ = false;
      nextGazeAt_ = now + 850 + esp_random() % 1350;
    } else {
      // A brief shift of both eyes, followed by a longer fixation.
      const unsigned direction = esp_random() % 8;
      constexpr Point positions[] = {
          {-2, -1}, {0, -2}, {2, -1}, {-3, 0}, {3, 0},
          {-2, 1}, {0, 0}, {2, 1},
      };
      nextGaze_ = positions[direction];
      gaze_ = {(gaze_.x + nextGaze_.x) / 2, (gaze_.y + nextGaze_.y) / 2};
      nextGazeAt_ = now + 22;
      saccadeInProgress_ = true;
    }
    auto &target = drawTarget();
    target.startWrite();
    target.fillRect(52, 119, 216, 44, kSkin);
    drawEyes(target);
    target.endWrite();
    if (buffered_) {
      M5.Display.setClipRect(52, 119, 216, 44);
      canvas_.pushSprite(0, 0);
      M5.Display.clearClipRect();
    }
  }

  void setMusicPlaying(bool playing, uint32_t now) {
    if (playing == (noteFrame_ != 0)) {
      return;
    }
    noteFrame_ = playing ? 1 : 0;
    lastMusicFrameAt_ = now;
    redrawMusicNote();
  }

  void updateMusicNote(uint32_t now) {
    if (now - lastMusicFrameAt_ >= 500) {
      lastMusicFrameAt_ = now;
      noteFrame_ = 3 - noteFrame_;
      redrawMusicNote();
    }
  }

  void setSubtitle(const String &text) {
    if (subtitle_ == text) return;
    subtitle_ = text;
    subtitleOffset_ = 0;
    redrawSubtitle();
  }

  void setBatteryStatus(int percent, bool charging) {
    const int level = percent < 0 ? -1 : min(100, percent);
    if (batteryPercent_ == level && charging_ == charging) return;
    batteryPercent_ = level;
    charging_ = charging;
    auto &target = drawTarget();
    target.startWrite();
    drawBattery(target);
    target.endWrite();
    pushArea(0, 0, kBatteryWidth, kBatteryHeight);
  }

  unsigned noteFrame() const { return noteFrame_; }

  unsigned expression() const { return expression_; }
  int gazeX() const { return gaze_.x; }
  int gazeY() const { return gaze_.y; }

 private:
  static constexpr int kWidth = 320;
  static constexpr int kHeight = 240;
  static constexpr int kSubtitleTop = 200;
  static constexpr int kBatteryWidth = 83;
  static constexpr int kBatteryHeight = 20;
  static constexpr uint16_t kSkin = 0xff9a;
  static constexpr uint16_t kHair = 0xb066;
  static constexpr uint16_t kBlush = 0xeacf;

  struct Point { int x; int y; };
  struct FringePoint {
    int x;
    int y;
    int bendFromPrevious;  // Vertical offset from the straight edge at its midpoint.
  };
  static constexpr FringePoint kFringe[] = {
      {0, 113, 0}, {107, 28, 19}, {160, 112, 15},
      {208, 25, 17}, {319, 107, 19},
  };

  int fringeAt(int x) const {
    for (size_t i = 1; i < sizeof(kFringe) / sizeof(kFringe[0]); ++i) {
      const auto &a = kFringe[i - 1];
      const auto &b = kFringe[i];
      if (x <= b.x) {
        const int width = b.x - a.x;
        const int offset = x - a.x;
        const int rise = (b.y - a.y) * offset * width;
        const int bend = 4 * b.bendFromPrevious * offset * (width - offset);
        return a.y + (rise + bend) / (width * width);
      }
    }
    return kFringe[sizeof(kFringe) / sizeof(kFringe[0]) - 1].y;
  }

  void curve(lgfx::LGFXBase &target, Point a, Point control, Point b,
             int radius, uint16_t color) {
    constexpr int steps = 24;
    for (int i = 0; i <= steps; ++i) {
      const int j = steps - i;
      const int x = (j * j * a.x + 2 * i * j * control.x + i * i * b.x) /
                    (steps * steps);
      const int y = (j * j * a.y + 2 * i * j * control.y + i * i * b.y) /
                    (steps * steps);
      target.fillCircle(x, y, radius, color);
    }
  }

  void drawHair(lgfx::LGFXBase &target) {
    for (int x = 0; x < kWidth; ++x) {
      target.drawFastVLine(x, 0, fringeAt(x) + 1, kHair);
    }
  }

  void drawNote(lgfx::LGFXBase &target, int x, int y, int height, int tilt) {
    const int radius = height >= 24 ? 2 : 1;
    const Point stemTop{x + height / 6 + tilt, y - height};
    const Point stemBottom{x + height / 6, y};
    target.fillEllipse(x, y, height / 5, height / 7, TFT_BLACK);
    curve(target, stemBottom,
          {(stemBottom.x + stemTop.x) / 2, (stemBottom.y + stemTop.y) / 2},
          stemTop, radius, TFT_BLACK);
    curve(target, stemTop, {stemTop.x + height / 5, stemTop.y + height / 7},
          {stemTop.x + height / 3, stemTop.y + height / 3}, radius, TFT_BLACK);
  }

  void drawMusicNote(lgfx::LGFXBase &target) {
    if (noteFrame_ == 1) {
      drawNote(target, 287, 75, 31, -9);
    } else if (noteFrame_ == 2) {
      drawNote(target, 270, 67, 26, 8);
      drawNote(target, 296, 80, 16, 4);
    }
  }

  void redrawMusicNote() {
    constexpr int left = 258;
    constexpr int top = 36;
    constexpr int width = 55;
    constexpr int height = 52;
    auto &target = drawTarget();
    target.startWrite();
    target.fillRect(left, top, width, height, kSkin);
    for (int x = left; x < left + width; ++x) {
      const int hairHeight = min(height, fringeAt(x) - top + 1);
      if (hairHeight > 0) {
        target.drawFastVLine(x, top, hairHeight, kHair);
      }
    }
    drawMusicNote(target);
    target.endWrite();
    if (buffered_) {
      M5.Display.setClipRect(left, top, width, height);
      canvas_.pushSprite(0, 0);
      M5.Display.clearClipRect();
    }
  }

  void drawEye(lgfx::LGFXBase &target, int x) {
    x += gaze_.x;
    const int y = 142 + gaze_.y;
    if (expression_ & 1) {
      curve(target, {x - 14, y + 4}, {x, y - 16}, {x + 14, y + 4}, 3, TFT_BLACK);
    } else {
      target.fillRoundRect(x - 10, y - 16, 20, 32, 10, TFT_BLACK);
    }
  }

  void drawEyes(lgfx::LGFXBase &target) {
    drawEye(target, 80);
    drawEye(target, 240);
  }

  void drawMouth(lgfx::LGFXBase &target) {
    curve(target, {143, 185}, {150, 203}, {160, 188}, 3, TFT_BLACK);
    curve(target, {160, 188}, {170, 203}, {177, 185}, 3, TFT_BLACK);
  }

  void drawCheek(lgfx::LGFXBase &target, int x) {
    curve(target, {x - 12, 169}, {x - 8, 179}, {x - 4, 169}, 2, kBlush);
    curve(target, {x - 4, 169}, {x, 179}, {x + 4, 169}, 2, kBlush);
    curve(target, {x + 4, 169}, {x + 8, 179}, {x + 12, 169}, 2, kBlush);
  }

  void pushArea(int x, int y, int width, int height) {
    if (!buffered_) return;
    M5.Display.setClipRect(x, y, width, height);
    canvas_.pushSprite(0, 0);
    M5.Display.clearClipRect();
  }

  void drawBattery(lgfx::LGFXBase &target) {
    target.fillRect(0, 0, kBatteryWidth, kBatteryHeight, kHair);
    target.drawRoundRect(4, 5, 20, 11, 2, TFT_WHITE);
    target.fillRect(24, 8, 2, 5, TFT_WHITE);
    if (batteryPercent_ >= 0) {
      target.fillRect(6, 7, (16 * batteryPercent_ + 50) / 100, 7,
                      batteryPercent_ <= 15 ? TFT_YELLOW : TFT_WHITE);
    }

    target.setTextSize(1);
    target.setTextDatum(lgfx::textdatum_t::top_left);
    target.setFont(&lgfx::fonts::efontJA_12);
    target.setTextColor(TFT_WHITE, kHair);
    const String label = batteryPercent_ < 0 ? String("--%") : String(batteryPercent_) + "%";
    target.drawString(label, 29, 4);

    if (charging_) {
      const int x = 31 + target.textWidth(label);
      target.fillTriangle(x + 6, 3, x, 11, x + 5, 11, TFT_YELLOW);
      target.fillTriangle(x + 9, 8, x + 3, 17, x + 4, 8, TFT_YELLOW);
    }
  }

  // Find the next UTF-8 code point boundary (never split a Japanese character).
  static unsigned nextCharacter(const String &text, unsigned offset) {
    unsigned next = offset + 1;
    while (next < text.length() && (uint8_t(text[next]) & 0xC0) == 0x80) ++next;
    return next;
  }

  void redrawSubtitle() {
    auto &target = drawTarget();
    target.startWrite();
    drawSubtitle(target);
    target.endWrite();
    pushArea(0, kSubtitleTop, kWidth, kHeight - kSubtitleTop);
    subtitleChangeAt_ = millis() + 4000;
  }

  void updateSubtitle(uint32_t now) {
    if (subtitleNextOffset_ >= subtitle_.length() ||
        static_cast<int32_t>(now - subtitleChangeAt_) < 0) return;
    subtitleOffset_ = subtitleNextOffset_;
    redrawSubtitle();
  }

  void drawSubtitle(lgfx::LGFXBase &target) {
    const int height = kHeight - kSubtitleTop;
    target.fillRect(0, kSubtitleTop, kWidth, height,
                    subtitle_.isEmpty() ? kSkin : TFT_BLACK);
    if (subtitle_.isEmpty()) {
      subtitleNextOffset_ = 0;
      return;
    }

    constexpr int margin = 5;
    constexpr int availableWidth = kWidth - margin * 2;
    target.setTextSize(1);
    target.setTextDatum(lgfx::textdatum_t::top_left);
    target.setFont(&lgfx::fonts::efontJA_16);
    target.setTextColor(TFT_WHITE, TFT_BLACK);

    String lines[2];
    unsigned offset = subtitleOffset_;
    for (int row = 0; row < 2 && offset < subtitle_.length(); ++row) {
      while (offset < subtitle_.length()) {
        const unsigned next = nextCharacter(subtitle_, offset);
        if (subtitle_[offset] == '\n') {
          offset = next;
          break;
        }
        const String character = subtitle_.substring(offset, next);
        if (target.textWidth(lines[row] + character) > availableWidth) break;
        lines[row] += character;
        offset = next;
      }
    }
    subtitleNextOffset_ = offset;
    const int y = kSubtitleTop + (lines[1].isEmpty() ? 12 : 3);
    target.drawString(lines[0], margin, y);
    if (!lines[1].isEmpty()) target.drawString(lines[1], margin, y + 18);
  }

  lgfx::LGFXBase &drawTarget() {
    return buffered_ ? static_cast<lgfx::LGFXBase &>(canvas_)
                     : static_cast<lgfx::LGFXBase &>(M5.Display);
  }

  void draw() {
    auto &target = drawTarget();
    target.startWrite();
    target.fillScreen(kSkin);
    drawHair(target);
    drawEyes(target);
    if (expression_ & 2) {
      drawMouth(target);
    }
    if (expression_ & 4) {
      drawCheek(target, 57);
      drawCheek(target, 263);
    }
    drawMusicNote(target);
    drawBattery(target);
    drawSubtitle(target);
    target.endWrite();
    if (buffered_) {
      canvas_.pushSprite(0, 0);
    }
  }

  M5Canvas canvas_{&M5.Display};
  bool buffered_ = false;
  Point gaze_{0, 0};
  Point nextGaze_{0, 0};
  uint32_t nextGazeAt_ = 0;
  bool saccadeInProgress_ = false;
  unsigned noteFrame_ = 0;
  uint32_t lastMusicFrameAt_ = 0;
  String subtitle_;
  unsigned subtitleOffset_ = 0;
  unsigned subtitleNextOffset_ = 0;
  uint32_t subtitleChangeAt_ = 0;
  int batteryPercent_ = -1;
  bool charging_ = false;
  unsigned expression_ = 0;  // Alternate eyes, mouth, and cheeks are bits 0, 1, and 2.
};
