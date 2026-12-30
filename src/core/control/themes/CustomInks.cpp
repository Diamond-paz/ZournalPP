#include "CustomInks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <utility>

#include "control/settings/Settings.h"

#include "PdfThemeRegistry.h"

namespace zournal::themes {

namespace {

constexpr const char* SETTINGS_ELEMENT = "zournalCustomInks";
constexpr const char* ORIGINAL_WHITE = "original-white";

std::vector<CustomInk>& customInks() {
    static std::vector<CustomInk> list;
    return list;
}

uint32_t rgbOf(Color c) { return uint32_t(c) & 0xFFFFFFU; }
Color opaque(uint32_t rgb) { return Color(rgb | 0xFF000000U); }

/// Lightness, chroma and hue as they are perceived (OKLCH)
struct Tone {
    double l = 0;
    double c = 0;
    double h = 0;
};

double toLinear(uint8_t v) {
    const double s = v / 255.0;
    return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
}

double luminance(Color c) {
    return 0.2126 * toLinear(c.red) + 0.7152 * toLinear(c.green) + 0.0722 * toLinear(c.blue);
}

double contrast(Color a, Color b) {
    const double first = luminance(a);
    const double second = luminance(b);
    return (std::max(first, second) + 0.05) / (std::min(first, second) + 0.05);
}

Tone toneOf(Color color) {
    const double r = toLinear(color.red);
    const double g = toLinear(color.green);
    const double b = toLinear(color.blue);
    const double l = std::cbrt(0.4122214708 * r + 0.5363325363 * g + 0.0514459929 * b);
    const double m = std::cbrt(0.2119034982 * r + 0.6806995451 * g + 0.1073969566 * b);
    const double s = std::cbrt(0.0883024619 * r + 0.2817188376 * g + 0.6299787005 * b);
    const double x = 1.9779984951 * l - 2.4285922050 * m + 0.4505937099 * s;
    const double y = 0.0259040371 * l + 0.7827717662 * m - 0.8086757660 * s;
    return {0.2104542553 * l + 0.7936177850 * m - 0.0040720468 * s, std::hypot(x, y), std::atan2(y, x)};
}

/// Red, green and blue, linear. They are not in the range 0 to 1 if there is no such color.
std::array<double, 3> toRgb(const Tone& tone) {
    const double x = tone.c * std::cos(tone.h);
    const double y = tone.c * std::sin(tone.h);
    const double l = std::pow(tone.l + 0.3963377774 * x + 0.2158037573 * y, 3);
    const double m = std::pow(tone.l - 0.1055613458 * x - 0.0638541728 * y, 3);
    const double s = std::pow(tone.l - 0.0894841775 * x - 1.2914855480 * y, 3);
    return {4.0767416621 * l - 3.3077115913 * m + 0.2309699292 * s,
            -1.2684380046 * l + 2.6097574011 * m - 0.3413193965 * s,
            -0.0041960863 * l - 0.7034186147 * m + 1.7076147010 * s};
}

/// The strongest color with this lightness and hue that is not stronger than the tone
Color colorOf(Tone tone) {
    tone.l = std::clamp(tone.l, 0.0, 1.0);
    auto exists = [&](double chroma) {
        const auto rgb = toRgb({tone.l, chroma, tone.h});
        return std::all_of(rgb.begin(), rgb.end(), [](double v) { return v >= -1e-4 && v <= 1 + 1e-4; });
    };
    if (!exists(tone.c)) {
        double low = 0;
        double high = tone.c;
        for (int i = 0; i < 16; ++i) {
            const double mid = (low + high) / 2;
            (exists(mid) ? low : high) = mid;
        }
        tone.c = low;
    }
    auto toByte = [](double v) {
        v = std::clamp(v, 0.0, 1.0);
        return static_cast<uint8_t>(std::lround(255 * (v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055)));
    };
    const auto rgb = toRgb(tone);
    return Color(toByte(rgb[0]), toByte(rgb[1]), toByte(rgb[2]));
}

Color inkOf(const PdfThemeDefinition& theme, InkSlot slot) {
    switch (slot) {
        case INK_RED:
            return theme.red;
        case INK_BLUE:
            return theme.blue;
        case INK_YELLOW:
            return theme.yellow;
        default:
            return theme.fg;
    }
}

/// How light the inks of the theme are. The yellow is light in most themes, dark or not, and says nothing about them.
double inkLightness(const PdfThemeDefinition& theme) { return (toneOf(theme.red).l + toneOf(theme.blue).l) / 2; }

/// How strong the inks of the theme are
double inkChroma(const PdfThemeDefinition& theme) {
    return (toneOf(theme.red).c + toneOf(theme.blue).c + toneOf(theme.yellow).c) / 3;
}

const CustomInk* findCustomInk(uint32_t document) {
    const auto& list = customInks();
    auto it = std::find_if(list.begin(), list.end(), [&](const auto& ink) { return rgbOf(ink.document) == document; });
    return it != list.end() ? &*it : nullptr;
}

void save(Settings* settings, const CustomInk& ink) {
    std::array<char, 16> name{};
    std::snprintf(name.data(), name.size(), "ink-%06x", static_cast<unsigned>(rgbOf(ink.document)));
    auto& element = settings->getCustomElement(SETTINGS_ELEMENT).child(name.data());
    element.setIntHex("document", static_cast<int>(rgbOf(ink.document)));
    element.setInt("slot", static_cast<int>(ink.slot) + 1);
    element.setIntHex("chosen", static_cast<int>(rgbOf(ink.chosen)));
    element.setString("theme", ink.theme);
    settings->customSettingsChanged();
}

/// Whether the color already has a meaning, for example as one of the reds
bool isTaken(uint32_t document) {
    const Color c = opaque(document);
    const auto slot = findInkSlot(c);
    // All colors that are nearly black count as black, but only pure black is common
    return findCustomInk(document) || (slot && (*slot != INK_BLACK || document == 0));
}

struct DocumentInk {
    Color color;
    bool isNew;
};
/// @param chosen Opaque
DocumentInk lookUpDocumentInk(InkSlot slot, Color chosen, const PdfThemeDefinition& theme) {
    // One of the original inks?
    for (size_t i = 0; i < INK_SLOT_COUNT; ++i) {
        const auto other = static_cast<InkSlot>(i);
        if (chosen == inkOf(theme, other) || (!theme.enabled && findInkSlot(chosen) == other && other != INK_BLACK)) {
            return {theme.enabled ? DEFAULT_INK_SLOT_COLORS[i] : chosen, false};
        }
    }
    // Chosen before?
    for (const auto& ink: customInks()) {
        if ((ink.slot == slot && ink.chosen == chosen && ink.theme == theme.id) ||
            (!theme.enabled && ink.document == chosen)) {
            return {ink.document, false};
        }
    }

    uint32_t document = rgbOf(carryInk(chosen, slot, theme, PdfThemeRegistry::findById(ORIGINAL_WHITE)));
    // A color of its own for the document. The difference cannot be seen.
    for (uint32_t i = 1; isTaken(document) && i < 0xFF; ++i) {
        const uint32_t blue = document & 0xFFU;
        document = (document & 0xFFFF00U) | (blue < 0x80 ? blue + 1 : blue - 1);
        if (i % 16 == 0) {
            document ^= 0x000100U;
        }
    }
    return {opaque(document), true};
}

}  // namespace

Color carryInk(Color chosen, InkSlot slot, const PdfThemeDefinition& from, const PdfThemeDefinition& to) {
    if (from.id == to.id) {
        return chosen;
    }
    Tone tone = toneOf(chosen);
    if (slot == INK_BLACK && from.isDark != to.isDark) {
        // This is what people write with: from dark on a light page to light on a dark one, just as far away from the page
        const double page = toneOf(from.bg).l;
        const double newPage = toneOf(to.bg).l;
        const double distance = std::max(from.isDark ? (tone.l - page) / (1 - page) : (page - tone.l) / page, 0.0);
        // A color must not end so close to black or white that it is none any more
        const double limit = 1 - 0.2 * std::clamp((tone.c - 0.03) / 0.06, 0.0, 1.0);
        tone.l = newPage + limit * distance * (to.isDark ? 1 - newPage : -newPage);
    } else {
        tone.l += inkLightness(to) - inkLightness(from);
    }
    tone.c *= std::clamp(inkChroma(to) / std::max(inkChroma(from), 0.01), 0.4, 2.5);

    // It must be possible to read it, but not better than in the theme in which it was chosen
    constexpr double GOOD_CONTRAST = 2.6;
    const double wanted = std::min(GOOD_CONTRAST, contrast(chosen, from.bg));
    Color color = colorOf(tone);
    for (int i = 0; i < 50 && contrast(color, to.bg) < wanted; ++i) {
        tone.l += to.isDark ? 0.02 : -0.02;
        color = colorOf(tone);
    }
    return color;
}

void loadCustomInks(Settings* settings, const InkSlotColors& slots) {
    auto& list = customInks();
    list.clear();
    for (auto& [name, element]: settings->getCustomElement(SETTINGS_ELEMENT).children()) {
        int document = 0;
        int slot = 0;
        int chosen = 0;
        std::string theme;
        if (element.getInt("document", document) && element.getInt("slot", slot) && element.getInt("chosen", chosen) &&
            element.getString("theme", theme) && slot >= 1 && slot <= static_cast<int>(INK_SLOT_COUNT)) {
            list.push_back({opaque(static_cast<uint32_t>(document) & 0xFFFFFFU), static_cast<InkSlot>(slot - 1),
                            opaque(static_cast<uint32_t>(chosen) & 0xFFFFFFU), theme});
        }
    }
    for (size_t i = 0; i < slots.size(); ++i) {
        if (!findInkSlot(slots[i]) && !findCustomInk(rgbOf(slots[i]))) {
            // Until now, such a color looked the same in all themes and was stored as it was
            list.push_back({opaque(rgbOf(slots[i])), static_cast<InkSlot>(i), opaque(rgbOf(slots[i])), ORIGINAL_WHITE});
            save(settings, list.back());
        }
    }
}

Color findDocumentInk(InkSlot slot, Color chosen, const PdfThemeDefinition& theme) {
    chosen.alpha = 0xff;
    return lookUpDocumentInk(slot, chosen, theme).color;
}

Color addCustomInk(Settings* settings, InkSlot slot, Color chosen, const PdfThemeDefinition& theme) {
    chosen.alpha = 0xff;
    const DocumentInk ink = lookUpDocumentInk(slot, chosen, theme);
    if (ink.isNew) {
        customInks().push_back({ink.color, slot, chosen, theme.id});
        save(settings, customInks().back());
    }
    return ink.color;
}

CustomInkLooks getCustomInkLooks(const PdfThemeDefinition& theme, bool lightMarker) {
    constexpr double MARKER_LIGHTNESS = 0.86;
    auto looks = std::make_shared<std::vector<CustomInkLook>>();
    if (theme.enabled) {
        for (const auto& ink: customInks()) {
            const Color pen = carryInk(ink.chosen, ink.slot, PdfThemeRegistry::findById(ink.theme), theme);
            Color highlighter = pen;
            if (Tone tone = toneOf(pen); lightMarker && ink.slot == INK_YELLOW && tone.l < MARKER_LIGHTNESS) {
                tone.l = MARKER_LIGHTNESS;
                highlighter = colorOf(tone);
            }
            looks->push_back({rgbOf(ink.document), pen, highlighter});
        }
    }
    return looks;
}

}  // namespace zournal::themes
