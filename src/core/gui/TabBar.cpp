#include "TabBar.h"

#include "util/gtk4_helper.h"

namespace zournal {

namespace {

struct TabClickContext {
    std::function<void(size_t)> fn;
    size_t index;
};

}  // namespace

TabBar::TabBar() {
    rootBox_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_set_name(rootBox_, "zournalTabBar");
    gtk_widget_set_can_focus(rootBox_, FALSE);

    scrolled_ = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled_), GTK_POLICY_AUTOMATIC, GTK_POLICY_NEVER);
    gtk_widget_set_hexpand(scrolled_, TRUE);
    gtk_widget_set_can_focus(scrolled_, FALSE);

    tabsBox_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
    gtk_widget_set_can_focus(tabsBox_, FALSE);
    gtk_container_add(GTK_CONTAINER(scrolled_), tabsBox_);

    reloadBtn_ = gtk_button_new_with_label("↻ Updated (F5)");
    gtk_widget_set_can_focus(reloadBtn_, FALSE);
    gtk_widget_set_tooltip_text(reloadBtn_, "Document updated on disk — click or press F5 to reload");
    gtk_button_set_relief(GTK_BUTTON(reloadBtn_), GTK_RELIEF_NONE);
    gtk_style_context_add_class(gtk_widget_get_style_context(reloadBtn_), "zournal-tab-reload");
    gtk_widget_set_no_show_all(reloadBtn_, TRUE);
    gtk_widget_hide(reloadBtn_);
    g_signal_connect(reloadBtn_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<TabBar*>(d);
                         if (self->onReloadExternal_) {
                             self->onReloadExternal_();
                         }
                     }),
                     this);

    stylusBtn_ = gtk_button_new_with_label("Stylus");
    gtk_widget_set_can_focus(stylusBtn_, FALSE);
    gtk_widget_set_tooltip_text(stylusBtn_, "Stylus & Hotkeys — live device readout, button profiles & capture");
    gtk_button_set_relief(GTK_BUTTON(stylusBtn_), GTK_RELIEF_NONE);
    gtk_style_context_add_class(gtk_widget_get_style_context(stylusBtn_), "zournal-tab-reload");
    g_signal_connect(stylusBtn_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<TabBar*>(d);
                         if (self->onOpenStylusSettings_) {
                             self->onOpenStylusSettings_();
                         }
                     }),
                     this);

    addBtn_ = gtk_button_new_with_label("+");
    gtk_widget_set_can_focus(addBtn_, FALSE);
    gtk_widget_set_tooltip_text(addBtn_, "New Tab (Ctrl+T)");
    gtk_button_set_relief(GTK_BUTTON(addBtn_), GTK_RELIEF_NONE);
    gtk_style_context_add_class(gtk_widget_get_style_context(addBtn_), "zournal-tab-add");
    g_signal_connect(addBtn_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<TabBar*>(d);
                         if (self->onNewTab_) {
                             self->onNewTab_();
                         }
                     }),
                     this);

    gtk_box_append(GTK_BOX(rootBox_), scrolled_);
    gtk_box_append(GTK_BOX(rootBox_), reloadBtn_);
    gtk_box_append(GTK_BOX(rootBox_), stylusBtn_);
    gtk_box_append(GTK_BOX(rootBox_), addBtn_);
    gtk_widget_show_all(rootBox_);
}

GtkWidget* TabBar::getWidget() const { return rootBox_; }

void TabBar::setVisible(bool visible) {
    if (rootBox_) {
        gtk_widget_set_visible(rootBox_, visible ? TRUE : FALSE);
    }
}

void TabBar::setExternalUpdateNotice(bool visible, const std::string& tooltip) {
    if (!reloadBtn_) {
        return;
    }
    if (!tooltip.empty()) {
        gtk_widget_set_tooltip_text(reloadBtn_, tooltip.c_str());
    }
    gtk_widget_set_visible(reloadBtn_, visible ? TRUE : FALSE);
}

void TabBar::setCallbacks(std::function<void(size_t)> onSelect, std::function<void(size_t)> onClose,
                          std::function<void()> onNewTab, std::function<void()> onReloadExternal,
                          std::function<void()> onOpenStylusSettings) {
    onSelect_ = std::move(onSelect);
    onClose_ = std::move(onClose);
    onNewTab_ = std::move(onNewTab);
    onReloadExternal_ = std::move(onReloadExternal);
    onOpenStylusSettings_ = std::move(onOpenStylusSettings);
}

void TabBar::rebuild(const std::vector<TabItemView>& items) {
    if (!tabsBox_) {
        return;
    }

    // Fast path: if only the active tab changed, toggle CSS classes in-place (zero widget churn!)
    if (items.size() == lastItems_.size() && items.size() == tabBoxes_.size()) {
        bool structureSame = true;
        for (size_t i = 0; i < items.size(); ++i) {
            if (items[i].title != lastItems_[i].title || items[i].dirty != lastItems_[i].dirty ||
                items[i].tooltip != lastItems_[i].tooltip) {
                structureSame = false;
                break;
            }
        }
        if (structureSame) {
            for (size_t i = 0; i < items.size(); ++i) {
                GtkStyleContext* sc = gtk_widget_get_style_context(tabBoxes_[i]);
                if (items[i].active) {
                    gtk_style_context_add_class(sc, "active");
                } else {
                    gtk_style_context_remove_class(sc, "active");
                }
            }
            lastItems_ = items;
            return;
        }
    }

    tabBoxes_.clear();
    GList* children = gtk_container_get_children(GTK_CONTAINER(tabsBox_));
    for (GList* it = children; it != nullptr; it = it->next) {
        gtk_widget_destroy(GTK_WIDGET(it->data));
    }
    g_list_free(children);

    tabBoxes_.reserve(items.size());
    for (size_t i = 0; i < items.size(); ++i) {
        const auto& item = items[i];

        GtkWidget* tabBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        gtk_style_context_add_class(gtk_widget_get_style_context(tabBox), "zournal-tab");
        if (item.active) {
            gtk_style_context_add_class(gtk_widget_get_style_context(tabBox), "active");
        }

        std::string text = (item.dirty ? "* " : "") + item.title;
        if (text.size() > 36) {
            text = text.substr(0, 33) + "...";
        }

        GtkWidget* selectBtn = gtk_button_new_with_label(text.c_str());
        gtk_widget_set_can_focus(selectBtn, FALSE);
        gtk_button_set_relief(GTK_BUTTON(selectBtn), GTK_RELIEF_NONE);
        if (!item.tooltip.empty()) {
            gtk_widget_set_tooltip_text(selectBtn, item.tooltip.c_str());
        }

        auto* selCtx = new TabClickContext{onSelect_, i};
        g_signal_connect_data(
                selectBtn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) {
                    auto* ctx = static_cast<TabClickContext*>(d);
                    if (ctx->fn) {
                        ctx->fn(ctx->index);
                    }
                }),
                selCtx, [](gpointer d, GClosure*) { delete static_cast<TabClickContext*>(d); }, GConnectFlags(0));

        // Middle-click closes tab
        auto* midCtx = new TabClickContext{onClose_, i};
        g_signal_connect_data(
                selectBtn, "button-press-event",
                G_CALLBACK(+[](GtkWidget*, GdkEventButton* ev, gpointer d) -> gboolean {
                    if (ev && ev->button == 2) {
                        auto* ctx = static_cast<TabClickContext*>(d);
                        if (ctx->fn) {
                            ctx->fn(ctx->index);
                        }
                        return TRUE;
                    }
                    return FALSE;
                }),
                midCtx, [](gpointer d, GClosure*) { delete static_cast<TabClickContext*>(d); }, GConnectFlags(0));

        GtkWidget* closeBtn = gtk_button_new_with_label("×");
        gtk_widget_set_can_focus(closeBtn, FALSE);
        gtk_button_set_relief(GTK_BUTTON(closeBtn), GTK_RELIEF_NONE);
        gtk_widget_set_tooltip_text(closeBtn, "Close Tab (Ctrl+W)");
        gtk_style_context_add_class(gtk_widget_get_style_context(closeBtn), "zournal-tab-close");

        auto* closeCtx = new TabClickContext{onClose_, i};
        g_signal_connect_data(
                closeBtn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) {
                    auto* ctx = static_cast<TabClickContext*>(d);
                    if (ctx->fn) {
                        ctx->fn(ctx->index);
                    }
                }),
                closeCtx, [](gpointer d, GClosure*) { delete static_cast<TabClickContext*>(d); }, GConnectFlags(0));

        gtk_box_append(GTK_BOX(tabBox), selectBtn);
        gtk_box_append(GTK_BOX(tabBox), closeBtn);
        gtk_box_append(GTK_BOX(tabsBox_), tabBox);
        tabBoxes_.push_back(tabBox);
    }

    lastItems_ = items;
    gtk_widget_show_all(tabsBox_);
}

}  // namespace zournal
