/*
 * Zournal++ (Xournal++ fork)
 *
 * Toolbar quick-toggle PDF theme switcher:
 *   - 6 enlarged circular swatches: Original White (fixed slot 0) + 5 customizable slots
 *   - Drag-and-drop popover menu listing all 19 themes
 */

#pragma once

#include <string>

#include "gui/toolbarMenubar/AbstractToolItem.h"

class Control;

class ThemeSwitcherItem: public AbstractToolItem {
public:
    explicit ThemeSwitcherItem(Control* control);
    ~ThemeSwitcherItem() override = default;

    xoj::util::WidgetSPtr createItem(bool horizontal) override;
    std::string getToolDisplayName() const override;
    GtkWidget* getNewToolIcon() const override;

    /**
     * Refresh all live swatch boxes and popover slot rows in-place WITHOUT
     * destroying the menuButton or closing an open GtkPopover.
     */
    static void refreshAllWidgets(Control* control);

private:
    Control* control = nullptr;
};
