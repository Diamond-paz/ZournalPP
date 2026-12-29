/*
 * Zournal++ (Xournal++ fork)
 *
 * The four ink colors of the toolbar: Black, Red, Blue and Yellow.
 *
 * A document always stores the color of the slot, never what a theme makes of it. ScreenRenderTheme::adaptInkColor()
 * replaces it by the color of the theme each time something is drawn. Old and new strokes therefore always match, and
 * the document does not change however often the theme does.
 *
 * The user may choose other colors for the slots. CustomInks.h makes them change with the theme, too.
 */

#pragma once

#include <array>
#include <cstddef>
#include <optional>

#include "util/Color.h"

class Settings;

namespace zournal::themes {

enum InkSlot : size_t { INK_BLACK = 0, INK_RED, INK_BLUE, INK_YELLOW, INK_SLOT_COUNT };

using InkSlotColors = std::array<Color, INK_SLOT_COUNT>;

inline constexpr InkSlotColors DEFAULT_INK_SLOT_COLORS = {Color{0xff000000U}, Color{0xffff0000U}, Color{0xff3333ccU},
                                                          Color{0xffffff00U}};

/// Translated name of the slot
const char* getInkSlotName(size_t slot);

/**
 * The slot whose default color this is. Apart from the four default colors, these are the reds, blues and yellows of the
 * palettes that earlier versions used for each theme, and the ones of the LaTeX Workshop PDF Reader. Alpha is ignored.
 */
std::optional<InkSlot> findInkSlot(Color c);

InkSlotColors loadInkSlotColors(Settings* settings);
void saveInkSlotColors(Settings* settings, const InkSlotColors& colors);

}  // namespace zournal::themes
