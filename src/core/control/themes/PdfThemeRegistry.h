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
    std::string paletteFilename = "xournal.gpl";
};

struct ScreenRenderTheme {
    bool enabled = false;
    bool isDark = false;
    Color bg = Colors::white;
    Color fg = Colors::black;
    Recolor recolor{};

    Color adaptInkColor(Color c) const;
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

    // Thread-safe active screen render theme (used by RenderJob, PreviewJob, StrokeView, BaseStrokeToolView)
    static void setActiveScreenTheme(const ScreenRenderTheme& theme);
    static ScreenRenderTheme getActiveScreenTheme();

    // Persistence helpers in Settings custom element "zournalThemes"
    static std::array<std::string, kCustomSlotCount> loadQuickSlots(Settings* settings);
    static void saveQuickSlots(Settings* settings, const std::array<std::string, kCustomSlotCount>& slots);
};

}  // namespace zournal::themes
