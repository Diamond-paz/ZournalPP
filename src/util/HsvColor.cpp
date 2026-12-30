#include "util/HsvColor.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace zournal {

HsvColor HsvColor::from(Color color, const HsvColor& before) {
    const double r = color.red / 255.0;
    const double g = color.green / 255.0;
    const double b = color.blue / 255.0;
    const double max = std::max({r, g, b});
    const double range = max - std::min({r, g, b});

    HsvColor res = before;
    res.value = max;
    if (max == 0) {
        return res;
    }
    res.saturation = range / max;
    if (range == 0) {
        return res;
    }
    if (max == r) {
        res.hue = 60 * (g - b) / range;
    } else if (max == g) {
        res.hue = 60 * (b - r) / range + 120;
    } else {
        res.hue = 60 * (r - g) / range + 240;
    }
    if (res.hue < 0) {
        res.hue += 360;
    }
    return res;
}

Color HsvColor::toColor() const {
    const double s = std::clamp(saturation, 0.0, 1.0);
    const double v = std::clamp(value, 0.0, 1.0);
    auto channel = [&](double offset) {
        double sector = std::fmod(offset + hue / 60, 6);
        if (sector < 0) {
            sector += 6;
        }
        const double part = std::clamp(std::min(sector, 4 - sector), 0.0, 1.0);
        return static_cast<uint8_t>(std::lround(255 * v * (1 - s * part)));
    };
    return {channel(5), channel(3), channel(1)};
}

std::string toHexString(Color color) {
    char text[8];
    std::snprintf(text, sizeof(text), "#%02X%02X%02X", color.red, color.green, color.blue);
    return text;
}

std::optional<Color> parseHexString(std::string_view text) {
    constexpr std::string_view SPACE = " \t\r\n";
    const auto start = text.find_first_not_of(SPACE);
    if (start == std::string_view::npos) {
        return std::nullopt;
    }
    text = text.substr(start, text.find_last_not_of(SPACE) - start + 1);
    if (text.front() == '#') {
        text.remove_prefix(1);
    }
    if (text.size() != 6 && text.size() != 3) {
        return std::nullopt;
    }
    uint32_t rgb = 0;
    for (const char c: text) {
        const int digit = c >= '0' && c <= '9' ? c - '0' :
                          c >= 'a' && c <= 'f' ? c - 'a' + 10 :
                          c >= 'A' && c <= 'F' ? c - 'A' + 10 :
                                                 -1;
        if (digit < 0) {
            return std::nullopt;
        }
        for (size_t i = 0; i < 6 / text.size(); ++i) {
            rgb = (rgb << 4U) | static_cast<uint32_t>(digit);
        }
    }
    return Color(0xff000000U | rgb);
}

}  // namespace zournal
