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
    if (!playing) {
      saccadeInProgress_ = false;
      nextGazeAt_ = now + 1100;
    }
    redrawMusicNote();
  }

  void updateMusicNote(uint32_t now) {
    if (now - lastMusicFrameAt_ >= 500) {
      lastMusicFrameAt_ = now;
      noteFrame_ = 3 - noteFrame_;
      redrawMusicNote();
    }
  }

  unsigned noteFrame() const { return noteFrame_; }

  unsigned expression() const { return expression_; }
  int gazeX() const { return gaze_.x; }
  int gazeY() const { return gaze_.y; }

 private:
  static constexpr int kWidth = 320;
  static constexpr int kHeight = 240;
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
    if (noteFrame_ == 1) {
      drawNote(target, 287, 75, 31, -9);
    } else if (noteFrame_ == 2) {
      drawNote(target, 270, 67, 26, 8);
      drawNote(target, 296, 80, 16, 4);
    }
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
  unsigned expression_ = 0;  // Alternate eyes, mouth, and cheeks are bits 0, 1, and 2.
};
