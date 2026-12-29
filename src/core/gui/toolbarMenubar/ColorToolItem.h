/*
 * Xournal++
 *
 * Part of the customizable toolbars
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>
#include <vector>

#include <gtk/gtk.h>  // for GtkWidget

#include "gui/toolbarMenubar/model/ColorPalette.h"
#include "util/Color.h"       // for Color
#include "util/NamedColor.h"  // for NamedColor

#include "AbstractToolItem.h"  // for AbstractToolItem

class Control;

class ColorToolItem: public AbstractToolItem {
public:
    ColorToolItem(Control* control, NamedColor namedColor);
    ColorToolItem(ColorToolItem const&) = delete;
    ColorToolItem(ColorToolItem&&) noexcept = delete;
    auto operator=(ColorToolItem const&) -> ColorToolItem& = delete;
    auto operator=(ColorToolItem&&) noexcept -> ColorToolItem& = delete;
    ~ColorToolItem() override;


public:
    std::string getToolDisplayName() const override;
    GtkWidget* getNewToolIcon() const override;

    Color getColor() const;

    /**
     * @brief Update Color based on (new) palette and the active theme
     *
     * @param palette
     */
    void updateColor(const Palette& palette);

    xoj::util::WidgetSPtr createItem(bool horizontal) override;

private:
    void refreshLiveButtons();
    /// The first colors of the palette are the ink slots, which can be customized
    bool isInkSlot() const;
    std::string getTooltip() const;
    /// A click on the selected color, or a right click, changes the slot
    void enableCustomizing(GtkWidget* btn);
    void showSlotMenu(GtkWidget* btn, const GdkEvent* event);

    Control* control;
    NamedColor namedColor;
    xoj::util::GVariantSPtr target;       ///< Contains the color in ARGB as a uint32_t
    bool pressedWhileSelected = false;
    std::vector<GtkWidget*> liveButtons;  ///< Live GtkToggleButton widgets updated in-place on theme switch
};
