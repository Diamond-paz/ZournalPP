/*
 * Zournal++ (Xournal++ fork)
 *
 * Semi-transparent PDF grid overlay toolbar item:
 *   - Toggle button (G hotkey)
 *   - Popover slider to adjust grid opacity (5% - 100%, default 31%)
 */

#pragma once

#include <string>

#include "gui/toolbarMenubar/AbstractToolItem.h"

class Control;

class GridOverlayItem: public AbstractToolItem {
public:
    explicit GridOverlayItem(Control* control);
    ~GridOverlayItem() override = default;

    xoj::util::WidgetSPtr createItem(bool horizontal) override;
    std::string getToolDisplayName() const override;
    GtkWidget* getNewToolIcon() const override;

    /**
     * Update toggle button state & icon in-place without reloading/destroying toolbars or popovers.
     */
    static void syncAllWidgets(bool enabled);

private:
    Control* control = nullptr;
};
