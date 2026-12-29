#include "PdfThemeRegistry.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "control/settings/Settings.h"

namespace zournal::themes {

namespace {

std::mutex gScreenThemeMutex;
ScreenRenderTheme gActiveScreenTheme{};

Color rgb(uint32_t hex) { return Color(hex | 0xFF000000U); }

ColorU8 toColorU8(Color c) { return ColorU8(c); }

}  // namespace

Color ScreenRenderTheme::adaptInkColor(Color c, bool highlighter) const {
    if (!enabled) {
        return c;
    }

    const int r = static_cast<int>(c.red);
    const int g = static_cast<int>(c.green);
    const int b = static_cast<int>(c.blue);
    const int maxC = std::max({r, g, b});
    const int minC = std::min({r, g, b});
    const int chroma = maxC - minC;

    // The four ink slots -> colors of the theme (preserves alpha)
    if (const auto slot = findInkSlot(c)) {
        Color out = inks[*slot];
        if (highlighter && !isDark && *slot == INK_YELLOW) {
            // A yellow that is readable as a pen on light paper is too dark to mark text
            out = DEFAULT_INK_SLOT_COLORS[INK_YELLOW];
        }
        out.alpha = c.alpha;
        return out;
    }

    if (isDark) {
        // Lift very dark chromatic ink slightly so strokes created in light mode remain crisp on dark backgrounds
        const double lum = 0.2126 * r + 0.7152 * g + 0.0722 * b;
        if (lum < 78.0 && chroma > 24) {
            constexpr double boost = 0.36;
            Color out;
            out.red = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(r + (255 - r) * boost)), 0, 255));
            out.green =
                    static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(g + (255 - g) * boost)), 0, 255));
            out.blue = static_cast<uint8_t>(std::clamp(static_cast<int>(std::lround(b + (255 - b) * boost)), 0, 255));
            out.alpha = c.alpha;
            return out;
        }
    }

    return c;
}

cairo_operator_t ScreenRenderTheme::highlighterOperator() const {
    return (enabled && isDark) ? CAIRO_OPERATOR_SCREEN : CAIRO_OPERATOR_MULTIPLY;
}

double ScreenRenderTheme::highlighterAlpha(double baseAlpha) const {
    if (enabled && isDark) {
        return std::min(0.42, baseAlpha);
    }
    return baseAlpha;
}

const std::vector<PdfThemeDefinition>& PdfThemeRegistry::allThemes() {
    static const std::vector<PdfThemeDefinition> kThemes = {
            // Fixed Slot 0 + core themes (subtle LaTeX Workshop PDF Reader-matching dark-tinted surroundBg)
            // Page and ink; window, accent and selection; red, blue and yellow ink
            {"original-white", "Original White", "Core", false, false, rgb(0xFFFFFF), rgb(0x000000),
             rgb(0x2A2A2E), rgb(0xFF0000), rgb(0x6495ED),
             rgb(0xFF0000), rgb(0x3333CC), rgb(0xFFFF00)},
            {"catppuccin-latte", "Catppuccin Latte", "Catppuccin", true, false, rgb(0xEFF1F5), rgb(0x4C4F69),
             rgb(0x2A2C36), rgb(0x7287FD), rgb(0x1E66F5),
             rgb(0xD20F39), rgb(0x1E66F5), rgb(0xDF8E1D)},
            {"nord-light", "Nord Light", "Core", true, false, rgb(0xECEFF4), rgb(0x3B4252),
             rgb(0x2E3440), rgb(0x5E81AC), rgb(0x81A1C1),
             rgb(0xBF616A), rgb(0x5E81AC), rgb(0xC99A2E)},
            {"sky-blue", "Sky Blue", "Core", true, false, rgb(0xBBC3CE), rgb(0x28374C),
             rgb(0x232A35), rgb(0x4B7BEC), rgb(0x5B8DEF),
             rgb(0xB91C1C), rgb(0x0B5CAD), rgb(0xB07D00)},
            {"firefox-sepia", "Sepia", "Core", true, false, rgb(0xF4ECD8), rgb(0x5B4636),
             rgb(0x2B2620), rgb(0xA1683A), rgb(0xC48F5A),
             rgb(0xC62828), rgb(0x0277BD), rgb(0xC99700)},
            {"nord-dark", "Nord Dark", "Core", true, true, rgb(0x2E3440), rgb(0xD8DEE9),
             rgb(0x242933), rgb(0x88C0D0), rgb(0x5E81AC),
             rgb(0xBF616A), rgb(0x81A1C1), rgb(0xEBCB8B)},
            {"dracula", "Dracula", "Dracula", true, true, rgb(0x282A36), rgb(0xF8F8F2),
             rgb(0x21222C), rgb(0xBD93F9), rgb(0x44475A),
             rgb(0xFF5555), rgb(0x7AA8FF), rgb(0xF1FA8C)},
            {"catppuccin-frappe", "Catppuccin Frappé", "Catppuccin", true, true, rgb(0x303446), rgb(0xC6D0F5),
             rgb(0x232634), rgb(0xBABBF1), rgb(0x8CAAEE),
             rgb(0xE78284), rgb(0x8CAAEE), rgb(0xE5C890)},
            {"catppuccin-macchiato", "Catppuccin Macchiato", "Catppuccin", true, true, rgb(0x24273A), rgb(0xCAD3F5),
             rgb(0x1E2030), rgb(0xB7BDF8), rgb(0x8AADF4),
             rgb(0xED8796), rgb(0x8AADF4), rgb(0xEED49F)},
            {"catppuccin-mocha", "Catppuccin Mocha", "Catppuccin", true, true, rgb(0x1E1E2E), rgb(0xCDD6F4),
             rgb(0x181825), rgb(0xB4BEFE), rgb(0x89B4FA),
             rgb(0xF38BA8), rgb(0x89B4FA), rgb(0xF9E2AF)},
            {"obsidian-dark", "Darker (Obsidian)", "Core", true, true, rgb(0x181A1F), rgb(0xD0D5DF),
             rgb(0x111317), rgb(0x58A6FF), rgb(0x388BFD),
             rgb(0xF85149), rgb(0x58A6FF), rgb(0xE3B341)},
            {"bw-inverted", "Pure B&W Inverted", "Core", true, true, rgb(0x000000), rgb(0xFFFFFF),
             rgb(0x0A0A0A), rgb(0xFFFFFF), rgb(0x448AFF),
             rgb(0xFF5252), rgb(0x448AFF), rgb(0xFFFF00)},

            // Additional Community Themes
            {"gruvbox-dark", "Gruvbox Dark", "Community", true, true, rgb(0x282828), rgb(0xEBDBB2),
             rgb(0x1D2021), rgb(0xFABD2F), rgb(0x83A598),
             rgb(0xFB4934), rgb(0x83A598), rgb(0xFABD2F)},
            {"gruvbox-light", "Gruvbox Light", "Community", true, false, rgb(0xFBF1C7), rgb(0x3C3836),
             rgb(0x2B2822), rgb(0xD79921), rgb(0x458588),
             rgb(0xCC241D), rgb(0x076678), rgb(0xD79921)},
            {"tokyo-night", "Tokyo Night", "Community", true, true, rgb(0x1A1B26), rgb(0xC0CAF5),
             rgb(0x16161E), rgb(0x7AA2F7), rgb(0x3D59A1),
             rgb(0xF7768E), rgb(0x7AA2F7), rgb(0xE0AF68)},
            {"solarized-light", "Solarized Light", "Community", true, false, rgb(0xFDF6E3), rgb(0x657B83),
             rgb(0x252A2C), rgb(0x268BD2), rgb(0x2AA198),
             rgb(0xDC322F), rgb(0x268BD2), rgb(0xB58900)},
            {"solarized-dark", "Solarized Dark", "Community", true, true, rgb(0x002B36), rgb(0x839496),
             rgb(0x122026), rgb(0x268BD2), rgb(0x2AA198),
             rgb(0xDC322F), rgb(0x268BD2), rgb(0xB58900)},
            {"everforest-dark", "Everforest Dark", "Community", true, true, rgb(0x2D353B), rgb(0xD3C6AA),
             rgb(0x232A2E), rgb(0xA7C080), rgb(0x7FBBB3),
             rgb(0xE67E80), rgb(0x7FBBB3), rgb(0xDBBC7F)},
            {"rose-pine", "Rosé Pine", "Community", true, true, rgb(0x191724), rgb(0xE0DEF4),
             rgb(0x191724), rgb(0xC4A7E7), rgb(0x9CCFD8),
             rgb(0xEB6F92), rgb(0x9CCFD8), rgb(0xF6C177)},
            {"warm-graph-cream", "Warm Graph Cream", "Community", true, false, rgb(0xF8EAD3), rgb(0x2A241E),
             rgb(0x2C2721), rgb(0xB4690E), rgb(0xD97706),
             rgb(0xC0271C), rgb(0x1D4FA8), rgb(0xC98A00)},
    };
    return kThemes;
}

const PdfThemeDefinition& PdfThemeRegistry::findById(const std::string& id) {
    const auto& list = allThemes();
    for (const auto& t: list) {
        if (t.id == id) {
            return t;
        }
    }
    return list.front();  // original-white
}

ScreenRenderTheme PdfThemeRegistry::makeScreenTheme(const PdfThemeDefinition& def) {
    ScreenRenderTheme st;
    st.enabled = def.enabled;
    st.isDark = def.isDark;
    st.bg = def.bg;
    st.fg = def.fg;
    st.inks = {def.fg, def.red, def.blue, def.yellow};
    // Note: Xournal++ Recolor(light, dark) maps white -> light (1st param) and black -> dark (2nd param).
    st.recolor = Recolor(toColorU8(def.bg), toColorU8(def.fg));
    return st;
}

void PdfThemeRegistry::setActiveScreenTheme(const ScreenRenderTheme& theme) {
    std::lock_guard<std::mutex> lock(gScreenThemeMutex);
    gActiveScreenTheme = theme;
}

ScreenRenderTheme PdfThemeRegistry::getActiveScreenTheme() {
    std::lock_guard<std::mutex> lock(gScreenThemeMutex);
    return gActiveScreenTheme;
}

namespace {
constexpr int kSlotsVersion = 2;
}

std::array<std::string, PdfThemeRegistry::kCustomSlotCount> PdfThemeRegistry::loadQuickSlots(Settings* settings) {
    // Default slots ordered lightest -> darkest (Slot 0 is fixed Original White)
    std::array<std::string, kCustomSlotCount> slots = {
            "catppuccin-latte", "firefox-sepia", "dracula", "catppuccin-mocha", "bw-inverted",
    };
    if (!settings) {
        return slots;
    }
    SElement& elem = settings->getCustomElement("zournalThemes");
    int ver = 0;
    if (!elem.getInt("slotsVersion", ver) || ver < kSlotsVersion) {
        elem.setInt("slotsVersion", kSlotsVersion);
        for (size_t i = 0; i < kCustomSlotCount; ++i) {
            elem.setString("slot" + std::to_string(i + 1), slots[i]);
        }
        settings->customSettingsChanged();
        return slots;
    }
    for (size_t i = 0; i < kCustomSlotCount; ++i) {
        std::string val;
        if (elem.getString("slot" + std::to_string(i + 1), val) && !val.empty()) {
            slots[i] = findById(val).id;
        }
    }
    return slots;
}

void PdfThemeRegistry::saveQuickSlots(Settings* settings,
                                      const std::array<std::string, kCustomSlotCount>& slots) {
    if (!settings) {
        return;
    }
    SElement& elem = settings->getCustomElement("zournalThemes");
    elem.setInt("slotsVersion", kSlotsVersion);
    for (size_t i = 0; i < kCustomSlotCount; ++i) {
        elem.setString("slot" + std::to_string(i + 1), findById(slots[i]).id);
    }
    settings->customSettingsChanged();
}

}  // namespace zournal::themes
