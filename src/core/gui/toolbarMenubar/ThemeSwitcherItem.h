/*
 * Zournal (Xournal++ fork)
 *
 * Toolbar quick-toggle PDF theme switcher:
 *   - 6 quick-toggle swatches: Original White (fixed slot 0) + 5 customizable slots
 *   - "More Themes" popover listing all 19 themes with direct apply + Pin to Slot 1..5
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

private:
    Control* control = nullptr;
};
