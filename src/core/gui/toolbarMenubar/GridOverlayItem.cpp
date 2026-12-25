#include "GridOverlayItem.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

#include <cairo.h>

#include "control/Control.h"
#include "util/gtk4_helper.h"
#include "util/i18n.h"
#include "util/raii/CairoWrappers.h"
#include "util/raii/GObjectSPtr.h"

namespace {

struct LiveGridToggle {
    GtkToggleButton* btn = nullptr;
    gulong handlerId = 0;
};

std::vector<LiveGridToggle> gLiveGridToggles;

GtkWidget* createGridIconWidget(int size, bool enabled) {
    xoj::util::CairoSurfaceSPtr surf(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size), xoj::util::adopt);
    xoj::util::CairoSPtr cr(cairo_create(surf.get()), xoj::util::adopt);

    const double pad = 2.0;
    const double span = size - 2.0 * pad;
    const double step = span / 3.0;

    if (enabled) {
        cairo_set_source_rgba(cr.get(), 0.35, 0.65, 1.0, 0.95);
    } else {
        cairo_set_source_rgba(cr.get(), 0.85, 0.88, 0.92, 0.92);
    }
    cairo_set_line_width(cr.get(), 1.3);

    for (int i = 0; i <= 3; ++i) {
        const double p = pad + i * step;
        cairo_move_to(cr.get(), p, pad);
        cairo_line_to(cr.get(), p, size - pad);
        cairo_move_to(cr.get(), pad, p);
        cairo_line_to(cr.get(), size - pad, p);
    }
    cairo_stroke(cr.get());

    xoj::util::GObjectSPtr<GdkPixbuf> pb(gdk_pixbuf_get_from_surface(surf.get(), 0, 0, size, size), xoj::util::adopt);
    GtkWidget* img = gtk_image_new_from_pixbuf(pb.get());
    gtk_widget_show(img);
    return img;
}

void unregisterGridToggle(GtkWidget* widget, gpointer) {
    auto* btn = GTK_TOGGLE_BUTTON(widget);
    gLiveGridToggles.erase(
            std::remove_if(gLiveGridToggles.begin(), gLiveGridToggles.end(),
                           [btn](const LiveGridToggle& entry) { return entry.btn == btn; }),
            gLiveGridToggles.end());
}

struct GridSliderData {
    Control* control;
    GtkLabel* valueLabel;
};

GtkWidget* buildGridPopover(Control* control) {
    GtkWidget* popover = gtk_popover_new(nullptr);
    gtk_style_context_add_class(gtk_widget_get_style_context(popover), "toolbar");

    GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(vbox, 10);
    gtk_widget_set_margin_end(vbox, 10);
    gtk_widget_set_margin_top(vbox, 8);
    gtk_widget_set_margin_bottom(vbox, 8);
    gtk_widget_set_size_request(vbox, 210, -1);

    GtkWidget* headerRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    GtkWidget* title = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(title), "<b>PDF Grid Opacity</b>");
    gtk_widget_set_halign(title, GTK_ALIGN_START);
    gtk_widget_set_hexpand(title, TRUE);
    gtk_box_append(GTK_BOX(headerRow), title);

    const int pct = static_cast<int>(std::lround(control->getPdfGridOverlayOpacity() * 100.0));
    GtkWidget* valLabel = gtk_label_new((std::to_string(pct) + "%").c_str());
    gtk_box_append(GTK_BOX(headerRow), valLabel);
    gtk_box_append(GTK_BOX(vbox), headerRow);

    GtkWidget* scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, 5.0, 100.0, 1.0);
    gtk_scale_set_draw_value(GTK_SCALE(scale), FALSE);
    gtk_range_set_value(GTK_RANGE(scale), pct);
    gtk_widget_set_hexpand(scale, TRUE);
    gtk_box_append(GTK_BOX(vbox), scale);

    auto* data = new GridSliderData{control, GTK_LABEL(valLabel)};
    g_signal_connect_data(
            scale, "value-changed",
            G_CALLBACK(+[](GtkRange* range, gpointer d) {
                auto* sdata = static_cast<GridSliderData*>(d);
                const double val = gtk_range_get_value(range);
                const int p = static_cast<int>(std::lround(val));
                gtk_label_set_text(sdata->valueLabel, (std::to_string(p) + "%").c_str());
                sdata->control->setPdfGridOverlayOpacity(val / 100.0);
                if (!sdata->control->isPdfGridOverlayEnabled()) {
                    sdata->control->setPdfGridOverlayEnabled(true);
                }
            }),
            data, [](gpointer d, GClosure*) { delete static_cast<GridSliderData*>(d); }, GConnectFlags(0));

    gtk_container_add(GTK_CONTAINER(popover), vbox);
    gtk_widget_show_all(vbox);
    return popover;
}

}  // namespace

GridOverlayItem::GridOverlayItem(Control* control):
        AbstractToolItem("GRID_OVERLAY", Category::NAVIGATION), control(control) {}

void GridOverlayItem::syncAllWidgets(bool enabled) {
    for (const auto& entry: gLiveGridToggles) {
        if (!entry.btn || !GTK_IS_TOGGLE_BUTTON(entry.btn)) {
            continue;
        }
        if (entry.handlerId != 0) {
            g_signal_handler_block(entry.btn, entry.handlerId);
        }
        gtk_toggle_button_set_active(entry.btn, enabled ? TRUE : FALSE);
        gtk_button_set_child(GTK_BUTTON(entry.btn), createGridIconWidget(18, enabled));
        if (entry.handlerId != 0) {
            g_signal_handler_unblock(entry.btn, entry.handlerId);
        }
    }
}

auto GridOverlayItem::createItem(bool horizontal) -> xoj::util::WidgetSPtr {
    GtkWidget* box = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 0);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "zournal-grid-box");

    const bool enabled = control->isPdfGridOverlayEnabled();
    GtkWidget* toggleBtn = gtk_toggle_button_new();
    gtk_widget_set_can_focus(toggleBtn, FALSE);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(toggleBtn), enabled ? TRUE : FALSE);
    gtk_button_set_child(GTK_BUTTON(toggleBtn), createGridIconWidget(18, enabled));
    gtk_widget_set_tooltip_text(toggleBtn, "PDF Grid Overlay (G)");

    gulong handlerId = g_signal_connect(
            toggleBtn, "toggled",
            G_CALLBACK(+[](GtkToggleButton* btn, gpointer ctrlPtr) {
                auto* ctrl = static_cast<Control*>(ctrlPtr);
                const bool on = gtk_toggle_button_get_active(btn);
                gtk_button_set_child(GTK_BUTTON(btn), createGridIconWidget(18, on));
                if (ctrl->isPdfGridOverlayEnabled() != on) {
                    ctrl->setPdfGridOverlayEnabled(on);
                }
            }),
            control);
    g_signal_connect(toggleBtn, "destroy", G_CALLBACK(unregisterGridToggle), nullptr);
    gLiveGridToggles.push_back(LiveGridToggle{GTK_TOGGLE_BUTTON(toggleBtn), handlerId});

    GtkWidget* menuBtn = gtk_menu_button_new();
    gtk_widget_set_can_focus(menuBtn, FALSE);
    gtk_menu_button_set_direction(GTK_MENU_BUTTON(menuBtn), horizontal ? GTK_ARROW_DOWN : GTK_ARROW_RIGHT);
    gtk_widget_set_tooltip_text(menuBtn, "Adjust PDF Grid Overlay Opacity");
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(menuBtn), buildGridPopover(control));

    gtk_box_append(GTK_BOX(box), toggleBtn);
    gtk_box_append(GTK_BOX(box), menuBtn);

    GtkToolItem* it = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(it), box);
    return xoj::util::WidgetSPtr(GTK_WIDGET(it), xoj::util::adopt);
}

auto GridOverlayItem::getToolDisplayName() const -> std::string { return _("PDF Grid Overlay"); }

auto GridOverlayItem::getNewToolIcon() const -> GtkWidget* { return createGridIconWidget(18, false); }
