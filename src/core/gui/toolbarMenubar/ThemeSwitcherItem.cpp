#include "ThemeSwitcherItem.h"

#include <cmath>
#include <string>
#include <vector>

#include <cairo.h>

#include "control/Control.h"
#include "control/themes/PdfThemeRegistry.h"
#include "util/Color.h"
#include "util/gtk4_helper.h"
#include "util/i18n.h"
#include "util/raii/CairoWrappers.h"
#include "util/raii/GObjectSPtr.h"

namespace {

using zournal::themes::PdfThemeDefinition;
using zournal::themes::PdfThemeRegistry;

GtkWidget* createThemeSwatchImage(const PdfThemeDefinition& def, int size) {
    xoj::util::CairoSurfaceSPtr surf(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size), xoj::util::adopt);
    xoj::util::CairoSPtr cr(cairo_create(surf.get()), xoj::util::adopt);

    const double mid = 0.5 * size;
    const double r = mid - 1.5;

    // Background circle
    Util::cairo_set_source_rgbi(cr.get(), def.bg, 1.0);
    cairo_arc(cr.get(), mid, mid, r, 0, 2 * M_PI);
    cairo_fill_preserve(cr.get());

    // Subtle rim
    cairo_set_source_rgba(cr.get(), 0.5, 0.5, 0.5, 0.75);
    cairo_set_line_width(cr.get(), 1.0);
    cairo_stroke(cr.get());

    // Inner foreground dot showing ink color contrast
    Util::cairo_set_source_rgbi(cr.get(), def.fg, 1.0);
    cairo_arc(cr.get(), mid, mid, r * 0.38, 0, 2 * M_PI);
    cairo_fill(cr.get());

    xoj::util::GObjectSPtr<GdkPixbuf> pb(gdk_pixbuf_get_from_surface(surf.get(), 0, 0, size, size), xoj::util::adopt);
    GtkWidget* img = gtk_image_new_from_pixbuf(pb.get());
    gtk_widget_show(img);
    return img;
}

struct ApplyThemeClickData {
    Control* control;
    std::string themeId;
    GtkPopover* popover;
};

struct PinSlotClickData {
    Control* control;
    std::string themeId;
    size_t slotIndex;  // 0..4 (corresponds to Slot 1..5)
    GtkPopover* popover;
};

GtkWidget* buildThemesPopover(Control* control) {
    GtkWidget* popover = gtk_popover_new(nullptr);
    gtk_style_context_add_class(gtk_widget_get_style_context(popover), "toolbar");

    GtkWidget* scrolled = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scrolled), 360);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scrolled), 340);

    GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(vbox, 8);
    gtk_widget_set_margin_end(vbox, 8);
    gtk_widget_set_margin_top(vbox, 8);
    gtk_widget_set_margin_bottom(vbox, 8);

    GtkWidget* header = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(header), "<b>PDF &amp; Stroke Themes</b>  <small>(Click to apply or pin to slot 1–5)</small>");
    gtk_widget_set_halign(header, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(vbox), header);

    const std::string activeId = control->getActivePdfThemeId();
    const auto slots = control->getQuickPdfThemeSlots();
    std::string lastCategory;

    for (const auto& theme: PdfThemeRegistry::allThemes()) {
        if (theme.category != lastCategory) {
            lastCategory = theme.category;
            GtkWidget* catLbl = gtk_label_new(nullptr);
            std::string markup = "<small><b>" + lastCategory + "</b></small>";
            gtk_label_set_markup(GTK_LABEL(catLbl), markup.c_str());
            gtk_widget_set_halign(catLbl, GTK_ALIGN_START);
            gtk_widget_set_margin_top(catLbl, 4);
            gtk_box_append(GTK_BOX(vbox), catLbl);
        }

        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);

        // Main apply button
        GtkWidget* applyBtn = gtk_button_new();
        gtk_widget_set_hexpand(applyBtn, TRUE);
        gtk_button_set_relief(GTK_BUTTON(applyBtn), GTK_RELIEF_NONE);
        GtkWidget* btnBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_box_append(GTK_BOX(btnBox), createThemeSwatchImage(theme, 16));
        std::string labelTxt = theme.name;
        if (theme.id == activeId) {
            labelTxt += "  ✓";
        }
        GtkWidget* nameLbl = gtk_label_new(labelTxt.c_str());
        gtk_widget_set_halign(nameLbl, GTK_ALIGN_START);
        gtk_box_append(GTK_BOX(btnBox), nameLbl);
        gtk_button_set_child(GTK_BUTTON(applyBtn), btnBox);

        auto* applyData = new ApplyThemeClickData{control, theme.id, GTK_POPOVER(popover)};
        g_signal_connect_data(
                applyBtn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) {
                    auto* data = static_cast<ApplyThemeClickData*>(d);
                    if (data->popover) {
                        gtk_popover_popdown(data->popover);
                    }
                    data->control->applyPdfTheme(data->themeId, true);
                }),
                applyData, [](gpointer d, GClosure*) { delete static_cast<ApplyThemeClickData*>(d); },
                GConnectFlags(0));

        gtk_box_append(GTK_BOX(row), applyBtn);

        // Pin buttons [1..5] for non-white themes (Slot 0 is always fixed Original White)
        if (theme.id != "original-white") {
            for (size_t s = 0; s < PdfThemeRegistry::kCustomSlotCount; ++s) {
                std::string num = std::to_string(s + 1);
                GtkWidget* pinBtn = gtk_button_new_with_label(num.c_str());
                std::string tip = "Pin \"" + theme.name + "\" to quick slot " + num;
                gtk_widget_set_tooltip_text(pinBtn, tip.c_str());
                if (slots[s] == theme.id) {
                    gtk_style_context_add_class(gtk_widget_get_style_context(pinBtn), "suggested-action");
                }
                auto* pinData = new PinSlotClickData{control, theme.id, s, GTK_POPOVER(popover)};
                g_signal_connect_data(
                        pinBtn, "clicked",
                        G_CALLBACK(+[](GtkButton*, gpointer d) {
                            auto* data = static_cast<PinSlotClickData*>(d);
                            if (data->popover) {
                                gtk_popover_popdown(data->popover);
                            }
                            data->control->setQuickPdfThemeSlot(data->slotIndex, data->themeId);
                            data->control->applyPdfTheme(data->themeId, true);
                        }),
                        pinData, [](gpointer d, GClosure*) { delete static_cast<PinSlotClickData*>(d); },
                        GConnectFlags(0));
                gtk_box_append(GTK_BOX(row), pinBtn);
            }
        }

        gtk_box_append(GTK_BOX(vbox), row);
    }

    gtk_container_add(GTK_CONTAINER(scrolled), vbox);
    gtk_container_add(GTK_CONTAINER(popover), scrolled);
    gtk_widget_show_all(scrolled);
    return popover;
}

}  // namespace

ThemeSwitcherItem::ThemeSwitcherItem(Control* control):
        AbstractToolItem("THEME_SWITCHER", Category::COLORS), control(control) {}

auto ThemeSwitcherItem::createItem(bool horizontal) -> xoj::util::WidgetSPtr {
    GtkWidget* box = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 2);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "zournal-theme-box");

    const std::string activeId = control->getActivePdfThemeId();
    const auto customSlots = control->getQuickPdfThemeSlots();

    std::vector<std::string> slotIds;
    slotIds.reserve(PdfThemeRegistry::kTotalQuickSlots);
    slotIds.emplace_back("original-white");
    for (const auto& s: customSlots) {
        slotIds.push_back(s);
    }

    for (size_t i = 0; i < slotIds.size(); ++i) {
        const auto& def = PdfThemeRegistry::findById(slotIds[i]);
        GtkWidget* btn = gtk_button_new();
        gtk_widget_set_can_focus(btn, FALSE);
        gtk_button_set_child(GTK_BUTTON(btn), createThemeSwatchImage(def, 16));
        gtk_style_context_add_class(gtk_widget_get_style_context(btn), "zournal-theme-swatch");
        if (def.id == activeId) {
            gtk_style_context_add_class(gtk_widget_get_style_context(btn), "active-theme");
        }
        std::string tip = "Theme: " + def.name + " (T to cycle)";
        gtk_widget_set_tooltip_text(btn, tip.c_str());

        auto* data = new ApplyThemeClickData{control, def.id, nullptr};
        g_signal_connect_data(
                btn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) {
                    auto* clickData = static_cast<ApplyThemeClickData*>(d);
                    clickData->control->applyPdfTheme(clickData->themeId, true);
                }),
                data, [](gpointer d, GClosure*) { delete static_cast<ApplyThemeClickData*>(d); }, GConnectFlags(0));

        gtk_box_append(GTK_BOX(box), btn);
    }

    // "More Themes" popover trigger
    GtkWidget* menuBtn = gtk_menu_button_new();
    gtk_widget_set_can_focus(menuBtn, FALSE);
    gtk_menu_button_set_direction(GTK_MENU_BUTTON(menuBtn), horizontal ? GTK_ARROW_DOWN : GTK_ARROW_RIGHT);
    gtk_widget_set_tooltip_text(menuBtn, "More PDF Themes & Quick Slots (T)");
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(menuBtn), buildThemesPopover(control));
    gtk_box_append(GTK_BOX(box), menuBtn);

    GtkToolItem* it = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(it), box);
    return xoj::util::WidgetSPtr(GTK_WIDGET(it), xoj::util::adopt);
}

auto ThemeSwitcherItem::getToolDisplayName() const -> std::string { return _("PDF Themes"); }

auto ThemeSwitcherItem::getNewToolIcon() const -> GtkWidget* {
    return createThemeSwatchImage(PdfThemeRegistry::findById("dracula"), 18);
}
