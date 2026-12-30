/*
 * Zournal++ (Xournal++ fork)
 *
 * This file is part of the Xournal UnitTests
 *
 * @license GNU GPLv2 or later
 */

#include <string>

#include <gtest/gtest.h>

#include "control/settings/Settings.h"
#include "control/themes/CustomInks.h"
#include "control/themes/InkSlots.h"
#include "control/themes/PdfThemeRegistry.h"

using namespace zournal::themes;

TEST(ControlCustomInks, testOriginalInksKeepTheirColor) {
    for (const auto& theme: PdfThemeRegistry::allThemes()) {
        if (theme.enabled) {
            EXPECT_EQ(findDocumentInk(INK_RED, theme.red, theme), DEFAULT_INK_SLOT_COLORS[INK_RED]);
            EXPECT_EQ(findDocumentInk(INK_BLUE, theme.blue, theme), DEFAULT_INK_SLOT_COLORS[INK_BLUE]);
        }
    }
}

TEST(ControlCustomInks, testChosenColorIsShownAndFollowsTheThemes) {
    Settings settings{fs::path{}};
    settings.transactionStart();  // Do not write a file
    loadCustomInks(&settings, DEFAULT_INK_SLOT_COLORS);

    const Color chosen(0xffe08020U);
    const auto& dracula = PdfThemeRegistry::findById("dracula");
    const Color preview = findDocumentInk(INK_BLUE, chosen, dracula);
    const Color document = addCustomInk(&settings, INK_BLUE, chosen, dracula);
    EXPECT_EQ(document, preview);  // What the dialog shows is what the document gets
    EXPECT_FALSE(findInkSlot(document));  // Strokes in the original colors must stay what they are
    EXPECT_EQ(addCustomInk(&settings, INK_BLUE, chosen, dracula), document);

    EXPECT_EQ(PdfThemeRegistry::makeScreenTheme(dracula).adaptInkColor(document), chosen);
    for (const std::string id: {"firefox-sepia", "nord-dark", "bw-inverted"}) {
        const auto& theme = PdfThemeRegistry::findById(id);
        const auto screen = PdfThemeRegistry::makeScreenTheme(theme);
        EXPECT_EQ(screen.adaptInkColor(document), carryInk(chosen, INK_BLUE, dracula, theme));
        EXPECT_EQ(screen.adaptInkColor(DEFAULT_INK_SLOT_COLORS[INK_BLUE]), theme.blue);
    }
}
