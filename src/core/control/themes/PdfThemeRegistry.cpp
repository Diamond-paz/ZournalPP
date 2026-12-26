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

Color ScreenRenderTheme::adaptInkColor(Color c) const {
    if (!enabled) {
        return c;
    }

    const int r = static_cast<int>(c.red);
    const int g = static_cast<int>(c.green);
    const int b = static_cast<int>(c.blue);
    const int maxC = std::max({r, g, b});
    const int minC = std::min({r, g, b});
    const int chroma = maxC - minC;

    // Adaptive black / near-black ink -> theme foreground color (preserves alpha)
    if (maxC <= 42 && chroma <= 24) {
        Color out = fg;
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
            {"original-white", "Original White", "Core", false, false, rgb(0xFFFFFF), rgb(0x000000), rgb(0x2A2A2E),
             rgb(0xFF0000), rgb(0x6495ED), "xournal.gpl"},
            {"catppuccin-latte", "Catppuccin Latte", "Catppuccin", true, false, rgb(0xEFF1F5), rgb(0x4C4F69),
             rgb(0x2A2C36), rgb(0x7287FD), rgb(0x1E66F5), "catppuccin-latte.gpl"},
            {"nord-light", "Nord Light", "Core", true, false, rgb(0xECEFF4), rgb(0x3B4252), rgb(0x2E3440),
             rgb(0x5E81AC), rgb(0x81A1C1), "nord-light.gpl"},
            {"sky-blue", "Sky Blue", "Core", true, false, rgb(0xBBC3CE), rgb(0x28374C), rgb(0x232A35),
             rgb(0x4B7BEC), rgb(0x5B8DEF), "sky-blue.gpl"},
            {"firefox-sepia", "Sepia", "Core", true, false, rgb(0xF4ECD8), rgb(0x5B4636), rgb(0x2B2620),
             rgb(0xA1683A), rgb(0xC48F5A), "firefox-sepia.gpl"},
            {"nord-dark", "Nord Dark", "Core", true, true, rgb(0x2E3440), rgb(0xD8DEE9), rgb(0x242933),
             rgb(0x88C0D0), rgb(0x5E81AC), "nord-dark.gpl"},
            {"dracula", "Dracula", "Dracula", true, true, rgb(0x282A36), rgb(0xF8F8F2), rgb(0x21222C), rgb(0xBD93F9),
             rgb(0x44475A), "dracula.gpl"},
            {"catppuccin-frappe", "Catppuccin Frappé", "Catppuccin", true, true, rgb(0x303446), rgb(0xC6D0F5),
             rgb(0x232634), rgb(0xBABBF1), rgb(0x8CAAEE), "catppuccin-frappe.gpl"},
            {"catppuccin-macchiato", "Catppuccin Macchiato", "Catppuccin", true, true, rgb(0x24273A), rgb(0xCAD3F5),
             rgb(0x1E2030), rgb(0xB7BDF8), rgb(0x8AADF4), "catppuccin-macchiato.gpl"},
            {"catppuccin-mocha", "Catppuccin Mocha", "Catppuccin", true, true, rgb(0x1E1E2E), rgb(0xCDD6F4),
             rgb(0x181825), rgb(0xB4BEFE), rgb(0x89B4FA), "catppuccin-mocha.gpl"},
            {"obsidian-dark", "Darker (Obsidian)", "Core", true, true, rgb(0x181A1F), rgb(0xD0D5DF), rgb(0x111317),
             rgb(0x58A6FF), rgb(0x388BFD), "obsidian-dark.gpl"},
            {"bw-inverted", "Pure B&W Inverted", "Core", true, true, rgb(0x000000), rgb(0xFFFFFF), rgb(0x0A0A0A),
             rgb(0xFFFFFF), rgb(0x448AFF), "bw-inverted.gpl"},

            // Additional Community Themes
            {"gruvbox-dark", "Gruvbox Dark", "Community", true, true, rgb(0x282828), rgb(0xEBDBB2), rgb(0x1D2021),
             rgb(0xFABD2F), rgb(0x83A598), "gruvbox-dark.gpl"},
            {"gruvbox-light", "Gruvbox Light", "Community", true, false, rgb(0xFBF1C7), rgb(0x3C3836), rgb(0x2B2822),
             rgb(0xD79921), rgb(0x458588), "gruvbox-light.gpl"},
            {"tokyo-night", "Tokyo Night", "Community", true, true, rgb(0x1A1B26), rgb(0xC0CAF5), rgb(0x16161E),
             rgb(0x7AA2F7), rgb(0x3D59A1), "tokyo-night.gpl"},
            {"solarized-light", "Solarized Light", "Community", true, false, rgb(0xFDF6E3), rgb(0x657B83),
             rgb(0x252A2C), rgb(0x268BD2), rgb(0x2AA198), "solarized-light.gpl"},
            {"solarized-dark", "Solarized Dark", "Community", true, true, rgb(0x002B36), rgb(0x839496), rgb(0x122026),
             rgb(0x268BD2), rgb(0x2AA198), "solarized-dark.gpl"},
            {"everforest-dark", "Everforest Dark", "Community", true, true, rgb(0x2D353B), rgb(0xD3C6AA),
             rgb(0x232A2E), rgb(0xA7C080), rgb(0x7FBBB3), "everforest-dark.gpl"},
            {"rose-pine", "Rosé Pine", "Community", true, true, rgb(0x191724), rgb(0xE0DEF4), rgb(0x191724),
             rgb(0xC4A7E7), rgb(0x9CCFD8), "rose-pine.gpl"},
            {"warm-graph-cream", "Warm Graph Cream", "Community", true, false, rgb(0xF8EAD3), rgb(0x2A241E),
             rgb(0x2C2721), rgb(0xB4690E), rgb(0xD97706), "xournal.gpl"},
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

std::string PdfThemeRegistry::loadActiveThemeId(Settings* settings) {
    if (!settings) {
        return "firefox-sepia";
    }
    std::string id;
    if (settings->getCustomElement("zournalThemes").getString("activeTheme", id) && !id.empty()) {
        return findById(id).id;
    }
    return "firefox-sepia";
}

void PdfThemeRegistry::saveActiveThemeId(Settings* settings, const std::string& themeId) {
    if (!settings) {
        return;
    }
    settings->getCustomElement("zournalThemes").setString("activeTheme", findById(themeId).id);
    settings->customSettingsChanged();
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
