/*
 * Zournal++ (Xournal++ fork)
 *
 * Toolbar item with a button for each size of the active tool, see Tool::getSizes(). The key B goes through the same ones.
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
