/*
 * Zournal++ (Xournal++ fork)
 *
 * Colors that the user has chosen for one of the four ink slots
 *
 * They change with the theme like the original ones. The document stores one color for each of them, and what is drawn
 * depends on the theme: the chosen color itself in the theme in which it was chosen, and in the others the same hue, as light
 * and as strong as the inks of that theme are. Everything that was drawn with such a color keeps doing that when the slot gets
 * another color, therefore they are never forgotten.
 */

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "util/Color.h"

#include "InkSlots.h"

class Settings;

namespace zournal::themes {

struct PdfThemeDefinition;

struct CustomInk {
    Color document;     ///< Stored in documents. This is also how it looks in Original White, when printed and exported
    InkSlot slot;
    Color chosen;
    std::string theme;  ///< The theme that was visible when it was chosen
};

/// What a theme makes of the custom inks
struct CustomInkLook {
    uint32_t document = 0;  ///< Without alpha
    Color pen;
    Color highlighter;
};
using CustomInkLooks = std::shared_ptr<const std::vector<CustomInkLook>>;

// These functions belong to the UI thread

/// Read them from the settings. Slots that were customized with an earlier version are added.
void loadCustomInks(Settings* settings, const InkSlotColors& slots);
/**
 * The user has chosen a color for the slot.
 * @return The color for the document. It may be one of the original colors, if that is what the theme shows as chosen.
 */
Color addCustomInk(Settings* settings, InkSlot slot, Color chosen, const PdfThemeDefinition& theme);
/// The color that addCustomInk() would return, for example for a preview. Nothing is stored.
Color findDocumentInk(InkSlot slot, Color chosen, const PdfThemeDefinition& theme);
/// @param lightMarker The yellow of the theme is too dark to mark text with, so the highlighter needs a lighter one
CustomInkLooks getCustomInkLooks(const PdfThemeDefinition& theme, bool lightMarker);

/// The color that belongs in theme `to` when it was chosen for the slot in theme `from`
Color carryInk(Color chosen, InkSlot slot, const PdfThemeDefinition& from, const PdfThemeDefinition& to);

}  // namespace zournal::themes
