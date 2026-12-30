#include "core/games/Accent.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace infinity::core::games {

namespace {

constexpr int kHues = 18;
constexpr float kLively = 0.3f, kBright = 0.25f, kLight = 0.42f;
constexpr float kLeast = 8; // of 60 x 90 samples' weight: less is a stain, not the picture's colour

struct Weighed {
    float weight = 0, r = 0, g = 0, b = 0;
};

float Hue(float r, float g, float b, float max, float chroma) { // 0..6
    if (max == r) return std::fmod((g - b) / chroma + 6, 6.0f);
    return max == g ? (b - r) / chroma + 2 : (r - g) / chroma + 4;
}

} // namespace

uint32_t AccentOf(const uint8_t *rgba, int width, int height, int pitch) {
    constexpr int kAcross = 60, kDown = 90; // samples
    if (!rgba || width <= 0 || height <= 0) return 0;
    std::array<Weighed, kHues> hues;
    for (int sy = 0; sy < kDown; ++sy)
        for (int sx = 0; sx < kAcross; ++sx) {
            const uint8_t *p = rgba + (sy * height / kDown) * pitch + (sx * width / kAcross) * 4;
            if (p[3] < 128) continue;
            const float r = p[0] / 255.0f, g = p[1] / 255.0f, b = p[2] / 255.0f;
            const float max = std::max({r, g, b}), chroma = max - std::min({r, g, b});
            if (max < kBright || chroma / max < kLively) continue;
            Weighed &hue = hues[static_cast<size_t>(std::min(kHues - 1, static_cast<int>(Hue(r, g, b, max, chroma) / 6 * kHues)))];
            hue.weight += chroma, hue.r += r * chroma, hue.g += g * chroma, hue.b += b * chroma;
        }
    const Weighed most = *std::max_element(hues.begin(), hues.end(), [](const Weighed &a, const Weighed &b) { return a.weight < b.weight; });
    if (most.weight < kLeast) return 0;
    float c[3] = {most.r / most.weight, most.g / most.weight, most.b / most.weight};
    const float light = 0.2126f * c[0] + 0.7152f * c[1] + 0.0722f * c[2];
    uint32_t out = 0xFF;
    for (float v : c) {
        if (light < kLight) v += (1 - v) * (kLight - light) / (1 - light); // towards white
        out = out << 8 | static_cast<uint32_t>(std::clamp(v * 255 + 0.5f, 0.0f, 255.0f));
    }
    return out;
}

} // namespace infinity::core::games
