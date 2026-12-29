#include "PdfThemeRegistry.h"

#include <algorithm>
#include <cmath>
#include <mutex>

#include "control/settings/Settings.h"
#include "util/i18n.h"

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

    if (customInks) {
        const uint32_t document = uint32_t(c) & 0xFFFFFFU;
        for (const auto& look: *customInks) {
            if (look.document == document) {
                Color out = highlighter ? look.highlighter : look.pen;
                out.alpha = c.alpha;
                return out;
            }
        }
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
        if (highlighter && !isDark && !hasOwnYellow && *slot == INK_YELLOW) {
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

Color ScreenRenderTheme::readableOnPage(Color c) const {
    if (!enabled) {
        return c;
    }
    auto luminance = [](Color col) {
        auto linear = [](uint8_t v) {
            const double s = v / 255.0;
            return s <= 0.04045 ? s / 12.92 : std::pow((s + 0.055) / 1.055, 2.4);
        };
        return 0.2126 * linear(col.red) + 0.7152 * linear(col.green) + 0.0722 * linear(col.blue);
    };
    constexpr double MIN_CONTRAST = 3.0;  // WCAG, graphical objects
    const double page = luminance(bg);
    Color out = c;
    for (int step = 1; step <= 10; ++step) {
        const double l = luminance(out);
        if ((std::max(l, page) + 0.05) / (std::min(l, page) + 0.05) >= MIN_CONTRAST) {
            break;
        }
        auto mix = [t = step / 10.0](uint8_t from, uint8_t to) {
            return static_cast<uint8_t>(std::lround(from + (to - from) * t));
        };
        out.red = mix(c.red, fg.red);
        out.green = mix(c.green, fg.green);
        out.blue = mix(c.blue, fg.blue);
    }
    return out;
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

namespace {
const std::vector<PdfThemeDefinition>& builtInThemes() {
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

constexpr const char* COLORS_ELEMENT = "zournalThemeColors";
constexpr const char* FIXED_THEME = "original-white";

/// The themes with the changes of the user
std::vector<PdfThemeDefinition>& themes() {
    static std::vector<PdfThemeDefinition> list = builtInThemes();
    return list;
}

Color& colorOf(PdfThemeDefinition& theme, ThemeColor which) {
    switch (which) {
        case ThemeColor::INK:
            return theme.fg;
        case ThemeColor::RED:
            return theme.red;
        case ThemeColor::BLUE:
            return theme.blue;
        case ThemeColor::YELLOW:
            return theme.yellow;
        case ThemeColor::WINDOW:
            return theme.surroundBg;
        case ThemeColor::BORDER:
            return theme.borderColor;
        case ThemeColor::SELECTION:
            return theme.selectionColor;
        default:
            return theme.bg;
    }
}

const char* attributeName(ThemeColor which) {
    switch (which) {
        case ThemeColor::INK:
            return "ink";
        case ThemeColor::RED:
            return "red";
        case ThemeColor::BLUE:
            return "blue";
        case ThemeColor::YELLOW:
            return "yellow";
        case ThemeColor::WINDOW:
            return "window";
        case ThemeColor::BORDER:
            return "border";
        case ThemeColor::SELECTION:
            return "selection";
        default:
            return "page";
    }
}

const PdfThemeDefinition* findBuiltIn(const std::string& id) {
    const auto& list = builtInThemes();
    auto it = std::find_if(list.begin(), list.end(), [&](const auto& t) { return t.id == id; });
    return it != list.end() ? &*it : nullptr;
}

/// Build the theme again from its original and the changes in the settings
void updateTheme(Settings* settings, const std::string& id) {
    const auto* original = findBuiltIn(id);
    if (!original) {
        return;
    }
    PdfThemeDefinition theme = *original;
    auto& all = settings->getCustomElement(COLORS_ELEMENT).children();
    if (auto it = all.find(id); it != all.end() && id != FIXED_THEME) {
        for (int i = 0; i < static_cast<int>(ThemeColor::COUNT); ++i) {
            const auto which = static_cast<ThemeColor>(i);
            if (int hex = 0; it->second.getInt(attributeName(which), hex)) {
                colorOf(theme, which) = rgb(static_cast<uint32_t>(hex) & 0xFFFFFFU);
            }
        }
        if (theme.bg != original->bg) {
            theme.isDark = 0.2126 * theme.bg.red + 0.7152 * theme.bg.green + 0.0722 * theme.bg.blue < 128;
        }
    }
    for (auto& t: themes()) {
        if (t.id == id) {
            t = theme;
        }
    }
}
}  // namespace

const char* getThemeColorName(ThemeColor which) {
    switch (which) {
        case ThemeColor::INK:
            return _("Text and black ink");
        case ThemeColor::RED:
            return _("Red ink");
        case ThemeColor::BLUE:
            return _("Blue ink");
        case ThemeColor::YELLOW:
            return _("Yellow ink");
        case ThemeColor::WINDOW:
            return _("Window behind the pages");
        case ThemeColor::BORDER:
            return _("Border of the page");
        case ThemeColor::SELECTION:
            return _("Selection");
        default:
            return _("Page");
    }
}

Color getThemeColor(const PdfThemeDefinition& theme, ThemeColor which) {
    return colorOf(const_cast<PdfThemeDefinition&>(theme), which);
}

const std::vector<PdfThemeDefinition>& PdfThemeRegistry::allThemes() { return themes(); }

void PdfThemeRegistry::loadCustomColors(Settings* settings) {
    for (const auto& t: builtInThemes()) {
        updateTheme(settings, t.id);
    }
}

void PdfThemeRegistry::setCustomColor(Settings* settings, const std::string& themeId, ThemeColor which, Color color) {
    const auto* original = findBuiltIn(themeId);
    if (!original || themeId == FIXED_THEME) {
        return;
    }
    if (getThemeColor(*original, which) == color) {
        restoreColor(settings, themeId, which);
        return;
    }
    settings->getCustomElement(COLORS_ELEMENT)
            .child(themeId)
            .setIntHex(attributeName(which), static_cast<int>(uint32_t(color) & 0xFFFFFFU));
    settings->customSettingsChanged();
    updateTheme(settings, themeId);
}

void PdfThemeRegistry::restoreColor(Settings* settings, const std::string& themeId, ThemeColor which) {
    auto& all = settings->getCustomElement(COLORS_ELEMENT).children();
    if (auto it = all.find(themeId); it != all.end()) {
        it->second.attributes().erase(attributeName(which));
        if (it->second.attributes().empty()) {
            all.erase(it);
        }
        settings->customSettingsChanged();
        updateTheme(settings, themeId);
    }
}

void PdfThemeRegistry::restoreColors(Settings* settings, const std::string& themeId) {
    if (settings->getCustomElement(COLORS_ELEMENT).children().erase(themeId) > 0) {
        settings->customSettingsChanged();
        updateTheme(settings, themeId);
    }
}

bool PdfThemeRegistry::hasCustomColors(const std::string& themeId) {
    const auto* original = findBuiltIn(themeId);
    if (!original) {
        return false;
    }
    const auto& theme = findById(themeId);
    for (int i = 0; i < static_cast<int>(ThemeColor::COUNT); ++i) {
        if (getThemeColor(theme, static_cast<ThemeColor>(i)) != getThemeColor(*original, static_cast<ThemeColor>(i))) {
            return true;
        }
    }
    return false;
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
    if (const auto* original = findBuiltIn(def.id)) {
        st.hasOwnYellow = original->yellow != def.yellow;
    }
    st.customInks = getCustomInkLooks(def, !def.isDark && !st.hasOwnYellow);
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

std::array<std::string, PdfThemeRegistry::kCustomSlotCount> PdfThemeRegistry::defaultQuickSlots() {
    // Ordered lightest -> darkest (Slot 0 is fixed Original White)
    return {"catppuccin-latte", "firefox-sepia", "dracula", "catppuccin-mocha", "bw-inverted"};
}

std::array<std::string, PdfThemeRegistry::kCustomSlotCount> PdfThemeRegistry::loadQuickSlots(Settings* settings) {
    auto slots = defaultQuickSlots();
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
