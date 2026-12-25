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

    addBtn_ = gtk_button_new_with_label("+");
    gtk_widget_set_can_focus(addBtn_, FALSE);
    gtk_widget_set_tooltip_text(addBtn_, "New Tab (Ctrl+T)");
    gtk_button_set_relief(GTK_BUTTON(addBtn_), GTK_RELIEF_NONE);
    g_signal_connect(addBtn_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<TabBar*>(d);
                         if (self->onNewTab_) {
                             self->onNewTab_();
                         }
                     }),
                     this);

    gtk_box_append(GTK_BOX(rootBox_), scrolled_);
    gtk_box_append(GTK_BOX(rootBox_), addBtn_);
    gtk_widget_show_all(rootBox_);
}

GtkWidget* TabBar::getWidget() const { return rootBox_; }

void TabBar::setVisible(bool visible) {
    if (rootBox_) {
        gtk_widget_set_visible(rootBox_, visible ? TRUE : FALSE);
    }
}

void TabBar::setCallbacks(std::function<void(size_t)> onSelect, std::function<void(size_t)> onClose,
                          std::function<void()> onNewTab) {
    onSelect_ = std::move(onSelect);
    onClose_ = std::move(onClose);
    onNewTab_ = std::move(onNewTab);
}

void TabBar::rebuild(const std::vector<TabItemView>& items) {
    if (!tabsBox_) {
        return;
    }

    GList* children = gtk_container_get_children(GTK_CONTAINER(tabsBox_));
    for (GList* it = children; it != nullptr; it = it->next) {
        gtk_widget_destroy(GTK_WIDGET(it->data));
    }
    g_list_free(children);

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
    }

    gtk_widget_show_all(tabsBox_);
}

}  // namespace zournal
