/*
 * Zournal (Xournal++ fork)
 *
 * Compact multi-file tab strip widget matching dark toolbar styling.
 */

#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include <gtk/gtk.h>

namespace zournal {

struct TabItemView {
    std::string title;
    std::string tooltip;
    bool active = false;
    bool dirty = false;
};

class TabBar {
public:
    TabBar();
    ~TabBar() = default;

    GtkWidget* getWidget() const;
    void setVisible(bool visible);

    void setCallbacks(std::function<void(size_t)> onSelect, std::function<void(size_t)> onClose,
                      std::function<void()> onNewTab, std::function<void()> onReloadExternal = {},
                      std::function<void()> onOpenStylusSettings = {});

    void rebuild(const std::vector<TabItemView>& items);
    void setExternalUpdateNotice(bool visible, const std::string& tooltip = {});

private:
    GtkWidget* rootBox_ = nullptr;
    GtkWidget* scrolled_ = nullptr;
    GtkWidget* tabsBox_ = nullptr;
    GtkWidget* reloadBtn_ = nullptr;
    GtkWidget* stylusBtn_ = nullptr;
    GtkWidget* addBtn_ = nullptr;

    std::vector<TabItemView> lastItems_;
    std::vector<GtkWidget*> tabBoxes_;

    std::function<void(size_t)> onSelect_;
    std::function<void(size_t)> onClose_;
    std::function<void()> onNewTab_;
    std::function<void()> onReloadExternal_;
    std::function<void()> onOpenStylusSettings_;
};

}  // namespace zournal
