#pragma once

#include <M5Unified.h>
#include <esp_random.h>

class TetoFace {
 public:
  void begin() {
    canvas_.setColorDepth(8);
    buffered_ = canvas_.createSprite(kWidth, kHeight) != nullptr;
    draw();
  }

  bool isHair(int x, int y) const {
    return x >= 0 && x < kWidth && y >= 0 && y <= fringeAt(x);
  }

  void changeExpression() {
    // 3 eyes x 6 mouths x 2 cheek styles, excluding the previous combination.
    expression_ = (expression_ + 1 + esp_random() % 35) % 36;
    draw();
  }

  unsigned expression() const { return expression_; }

 private:
  static constexpr int kWidth = 320;
  static constexpr int kHeight = 240;
  static constexpr uint16_t kSkin = 0xff9a;
  static constexpr uint16_t kHair = 0xb066;
  static constexpr uint16_t kHairShadow = 0x7005;
  static constexpr uint16_t kHairHighlight = 0xd22e;
  static constexpr uint16_t kInk = 0x5908;
  static constexpr uint16_t kBlush = 0xeacf;
  static constexpr uint16_t kEyeLight = 0xffbd;

  struct Point { int x; int y; };
  static constexpr Point kFringe[] = {
      {0, 79}, {32, 113}, {94, 52}, {148, 105},
      {165, 102}, {203, 51}, {249, 94}, {264, 88}, {319, 43},
  };

  int fringeAt(int x) const {
    for (size_t i = 1; i < sizeof(kFringe) / sizeof(kFringe[0]); ++i) {
      const Point a = kFringe[i - 1];
      const Point b = kFringe[i];
      if (x <= b.x) {
        return a.y + (b.y - a.y) * (x - a.x) / (b.x - a.x);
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
      const int edge = fringeAt(x);
      target.drawFastVLine(x, 0, edge + 1, kHairShadow);
      target.drawFastVLine(x, 0, edge - 4, kHair);
    }
    curve(target, {62, 7}, {61, 33}, {35, 71}, 2, kHairHighlight);
    curve(target, {162, 9}, {164, 44}, {150, 77}, 2, kHairHighlight);
    curve(target, {275, 8}, {268, 36}, {251, 61}, 2, kHairHighlight);
  }

  void drawEye(lgfx::LGFXBase &target, int x, unsigned style) {
    constexpr int y = 142;
    switch (style) {
      case 0:
        target.fillEllipse(x, y, 11, 17, kInk);
        target.fillEllipse(x - 3, y - 5, 3, 5, kEyeLight);
        break;
      case 1:
        curve(target, {x - 14, y + 4}, {x, y - 16}, {x + 14, y + 4}, 3, kInk);
        break;
      case 2:
        curve(target, {x - 14, y - 3}, {x, y + 17}, {x + 14, y - 3}, 3, kInk);
        break;
    }
  }

  void drawMouth(lgfx::LGFXBase &target, unsigned style) {
    switch (style) {
      case 0: break;
      case 1:
        target.fillEllipse(160, 190, 17, 12, kInk);
        target.fillRect(141, 176, 39, 11, kSkin);
        target.drawFastHLine(144, 186, 33, kInk);
        target.fillEllipse(160, 194, 8, 3, kBlush);
        break;
      case 2:
        target.fillEllipse(160, 190, 12, 15, kInk);
        target.fillEllipse(160, 190, 7, 10, kBlush);
        break;
      case 3:
        curve(target, {145, 184}, {159, 205}, {175, 184}, 3, kInk);
        break;
      case 4:
        target.fillRoundRect(147, 187, 27, 6, 3, kInk);
        break;
      case 5:
        curve(target, {143, 185}, {150, 203}, {160, 188}, 3, kInk);
        curve(target, {160, 188}, {170, 203}, {177, 185}, 3, kInk);
        break;
    }
  }

  void drawCheek(lgfx::LGFXBase &target, int x) {
    curve(target, {x - 12, 169}, {x - 8, 179}, {x - 4, 169}, 2, kBlush);
    curve(target, {x - 4, 169}, {x, 179}, {x + 4, 169}, 2, kBlush);
    curve(target, {x + 4, 169}, {x + 8, 179}, {x + 12, 169}, 2, kBlush);
  }

  void draw() {
    lgfx::LGFXBase &target = buffered_ ? static_cast<lgfx::LGFXBase &>(canvas_)
                                       : static_cast<lgfx::LGFXBase &>(M5.Display);
    target.startWrite();
    target.fillScreen(kSkin);
    drawHair(target);
    const unsigned eyes = expression_ % 3;
    drawEye(target, 100, eyes);
    drawEye(target, 220, eyes);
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
  unsigned expression_ = 24;  // Open eyes, round mouth, and cheek marks.
};
