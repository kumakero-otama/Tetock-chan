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
    // 3 eyes x 6 mouths x 2 cheek styles, excluding the previous combination.
    expression_ = (expression_ + 1 + esp_random() % 35) % 36;
    draw();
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
      {0, 48, 0}, {47, 112, 9}, {105, 49, 5}, {169, 105, -8},
      {218, 43, 7}, {263, 103, -7}, {319, 39, 9},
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

  void drawEye(lgfx::LGFXBase &target, int x, unsigned style) {
    x += gaze_.x;
    const int y = 142 + gaze_.y;
    switch (style) {
      case 0:
        target.fillRoundRect(x - 10, y - 16, 20, 32, 10, TFT_BLACK);
        break;
      case 1:
        curve(target, {x - 14, y + 4}, {x, y - 16}, {x + 14, y + 4}, 3, TFT_BLACK);
        break;
      case 2:
        curve(target, {x - 14, y - 3}, {x, y + 17}, {x + 14, y - 3}, 3, TFT_BLACK);
        break;
    }
  }

  void drawEyes(lgfx::LGFXBase &target) {
    const unsigned style = expression_ % 3;
    drawEye(target, 80, style);
    drawEye(target, 240, style);
  }

  void drawMouth(lgfx::LGFXBase &target, unsigned style) {
    switch (style) {
      case 0: break;
      case 1:
        target.fillEllipse(160, 190, 17, 12, TFT_BLACK);
        target.fillEllipse(160, 190, 14, 9, kSkin);
        target.fillRect(141, 176, 39, 10, kSkin);
        target.fillRoundRect(144, 186, 33, 3, 1, TFT_BLACK);
        break;
      case 2:
        target.fillEllipse(160, 190, 12, 15, TFT_BLACK);
        target.fillEllipse(160, 190, 9, 12, kSkin);
        break;
      case 3:
        curve(target, {145, 184}, {159, 205}, {175, 184}, 3, TFT_BLACK);
        break;
      case 4:
        target.fillRoundRect(147, 187, 27, 6, 3, TFT_BLACK);
        break;
      case 5:
        curve(target, {143, 185}, {150, 203}, {160, 188}, 3, TFT_BLACK);
        curve(target, {160, 188}, {170, 203}, {177, 185}, 3, TFT_BLACK);
        break;
    }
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
    drawMouth(target, expression_ / 3 % 6);
    if (expression_ >= 18) {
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
  unsigned expression_ = 24;  // Open eyes, round mouth, and cheek marks.
};
