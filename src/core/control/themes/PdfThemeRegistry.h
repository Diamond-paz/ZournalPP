/*
 * Zournal (Xournal++ fork)
 *
 * Unified dynamic PDF & stroke annotation theme registry (19 themes + 6 quick-toggle slots).
 */

#pragma once

#include <array>
#include <string>
#include <vector>

#include <cairo.h>

#include "util/Color.h"
#include "util/Recolor.h"

#include "CustomInks.h"
#include "InkSlots.h"

class Settings;

namespace zournal::themes {

struct PdfThemeDefinition {
    std::string id;
    std::string name;
    std::string category;
    bool enabled = false;
    bool isDark = false;
    Color bg = Colors::white;
    Color fg = Colors::black;
    Color surroundBg = Color(0xDCDCDC);
    Color borderColor = Color(0xFF0000);
    Color selectionColor = Color(0x6495ED);
    // What the theme makes of the other three ink slots. fg is the black one.
    Color red = DEFAULT_INK_SLOT_COLORS[INK_RED];
    Color blue = DEFAULT_INK_SLOT_COLORS[INK_BLUE];
    Color yellow = DEFAULT_INK_SLOT_COLORS[INK_YELLOW];
};

/// The colors of a theme that can be edited
enum class ThemeColor { PAGE, INK, RED, BLUE, YELLOW, WINDOW, BORDER, SELECTION, COUNT };

const char* getThemeColorName(ThemeColor which);
Color getThemeColor(const PdfThemeDefinition& theme, ThemeColor which);

struct ScreenRenderTheme {
    bool enabled = false;
    bool isDark = false;
    bool hasOwnYellow = false;  ///< The user has chosen the yellow, so it is good enough for the highlighter
    Color bg = Colors::white;
    Color fg = Colors::black;
    InkSlotColors inks = DEFAULT_INK_SLOT_COLORS;
    CustomInkLooks customInks;  ///< What it makes of the colors that the user has chosen for the slots
    Recolor recolor{};

    /// The color to draw with for a color of the document
    Color adaptInkColor(Color c, bool highlighter = false) const;
    /// A color for thin lines on top of the page: c, or as much of the ink color added as it takes to be seen
    Color readableOnPage(Color c) const;
    cairo_operator_t highlighterOperator() const;
    double highlighterAlpha(double baseAlpha) const;
};

class PdfThemeRegistry {
public:
    static constexpr size_t kCustomSlotCount = 5;
    static constexpr size_t kTotalQuickSlots = 6;  // Slot 0 = fixed Original White + 5 customizable slots
    /// The program starts with the theme in quick slot 2
    static constexpr size_t kStartupSlot = 1;
    /// An editor in dark mode opens files with the theme in quick slot 3
    static constexpr size_t kDarkEditorSlot = 2;

    static const std::vector<PdfThemeDefinition>& allThemes();
    static const PdfThemeDefinition& findById(const std::string& id);
    static ScreenRenderTheme makeScreenTheme(const PdfThemeDefinition& def);

    // The colors that the user has changed, in the settings element "zournalThemeColors". Original White cannot be
    // changed. These functions belong to the UI thread, like the references that allThemes() and findById() return.
    static void loadCustomColors(Settings* settings);
    static void setCustomColor(Settings* settings, const std::string& themeId, ThemeColor which, Color color);
    static void restoreColor(Settings* settings, const std::string& themeId, ThemeColor which);
    static void restoreColors(Settings* settings, const std::string& themeId);
    static bool hasCustomColors(const std::string& themeId);

    // Thread-safe active screen render theme (used by RenderJob, PreviewJob, StrokeView, BaseStrokeToolView)
    static void setActiveScreenTheme(const ScreenRenderTheme& theme);
    static ScreenRenderTheme getActiveScreenTheme();

    // Persistence helpers in Settings custom element "zournalThemes"
    static std::array<std::string, kCustomSlotCount> defaultQuickSlots();
    static std::array<std::string, kCustomSlotCount> loadQuickSlots(Settings* settings);
    static void saveQuickSlots(Settings* settings, const std::array<std::string, kCustomSlotCount>& slots);
};

}  // namespace zournal::themes
