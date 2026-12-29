/*
 * Zournal++ (Xournal++ fork)
 *
 * Toolbar item that shows the brush size of the active tool: a picture of it and the width in millimeters.
 * A click goes on to the next size, like the key B.
 */

#pragma once

#include <string>

#include "gui/toolbarMenubar/AbstractToolItem.h"

class Control;

class BrushSizeItem: public AbstractToolItem {
public:
    explicit BrushSizeItem(Control* control);
    ~BrushSizeItem() override = default;

    xoj::util::WidgetSPtr createItem(bool horizontal) override;
    std::string getToolDisplayName() const override;
    GtkWidget* getNewToolIcon() const override;

    /// To be called when the tool or its size has changed
    static void refreshAllWidgets(const Control* control);

private:
    Control* control = nullptr;
};
