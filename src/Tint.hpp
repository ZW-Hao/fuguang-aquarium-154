// SPDX-License-Identifier: MIT
#pragma once
#include <cmath>
#include <cstdint>

namespace blue {
// The display task owns one instance. Pass a *fresh* 240x240 RGB565 image
// after Blue::draw, before overlays and conversion to the panel byte order.
class Tint final {
  public:
    void apply(uint16_t* frame, int hue) {
        if (!frame || hue <= 0 || hue >= 360) return;
        if (hue != angle_) prepare(hue);
        const auto m = matrix_;
        for (int i = 0; i < 240 * 240; ++i) {
            const uint16_t p = frame[i];
            if (!p) continue;
            const int r = p >> 11, g = (p >> 5) & 63, b = p & 31;
            frame[i] = uint16_t((m.r.channel(r,g,b,31) << 11) |
                                (m.g.channel(r,g,b,63) << 5) |
                                 m.b.channel(r,g,b,31));
        }
    }

  private:
    static constexpr int bits = 22, one = 1 << bits;
    struct Row {
        int32_t rr, gg, bb;
        int channel(int r, int g, int b, int limit) const {
            const int32_t sum = rr*r + gg*g + bb*b + one/2;
            return sum <= 0 ? 0 : (sum >= limit*one ? limit : sum >> bits);
        }
    };
    struct Matrix { Row r, g, b; } matrix_{};
    int angle_ = 0;

    // CSS hue-rotate operates in sRGB. Fold each 5/6-bit input and output
    // range into its coefficient. Each normalized row has absolute sum < 4,
    // so 4 * 63 * 2^22 plus rounding fits comfortably in signed 32 bits.
    static Row row(double r, double g, double b, int limit) {
        const double scale = double(limit) * one;
        return {int32_t(std::lround(r * scale / 31)),
                int32_t(std::lround(g * scale / 63)),
                int32_t(std::lround(b * scale / 31))};
    }
    void prepare(int hue) {
        const double angle = hue * (3.14159265358979323846 / 180.0);
        const double c = std::cos(angle), s = std::sin(angle);
        matrix_ = {
            row(.213 + .787*c - .213*s, .715 - .715*c - .715*s, .072 - .072*c + .928*s, 31),
            row(.213 - .213*c + .143*s, .715 + .285*c + .140*s, .072 - .072*c - .283*s, 63),
            row(.213 - .213*c - .787*s, .715 - .715*c + .715*s, .072 + .928*c + .072*s, 31)
        };
        angle_ = hue;
    }
};
} // namespace blue
