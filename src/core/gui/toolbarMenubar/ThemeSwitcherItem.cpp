#include "ThemeSwitcherItem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

#include <cairo.h>

#include "control/Control.h"
#include "control/themes/PdfThemeRegistry.h"
#include "util/Color.h"
#include "util/Util.h"
#include "util/gtk4_helper.h"
#include "util/i18n.h"
#include "util/raii/CairoWrappers.h"
#include "util/raii/GObjectSPtr.h"

namespace {

using zournal::themes::PdfThemeDefinition;
using zournal::themes::PdfThemeRegistry;
using zournal::themes::ThemeColor;

constexpr guint kDragInfoThemeId = 1;
const GtkTargetEntry kThemeTarget[] = {
        {const_cast<gchar*>("application/x-zournal-theme-id"), GTK_TARGET_SAME_APP, kDragInfoThemeId}};

struct LiveSwatchContainer {
    GtkWidget* box = nullptr;
    Control* control = nullptr;
    bool isPopoverSlotsRow = false;
};

struct LiveThemeMenuRow {
    GtkWidget* button = nullptr;
    GtkLabel* label = nullptr;
    GtkImage* swatch = nullptr;
    Control* control = nullptr;
    std::string themeId;
    std::string themeName;
};

std::vector<LiveSwatchContainer> gLiveSwatchContainers;
std::vector<LiveThemeMenuRow> gLiveThemeMenuRows;

/// The submenu with the colors of a theme, and the pages of the menu that it belongs to
struct LiveThemeEditor {
    GtkWidget* popover = nullptr;
    GtkWidget* stack = nullptr;
    GtkWidget* page = nullptr;
    GtkWidget* restoreSlots = nullptr;
    Control* control = nullptr;
    std::string themeId;
};
std::vector<LiveThemeEditor> gLiveThemeEditors;

constexpr const char* THEMES_PAGE = "themes";
constexpr const char* COLORS_PAGE = "colors";

void unregisterThemeEditor(GtkWidget* widget, gpointer) {
    std::erase_if(gLiveThemeEditors, [widget](const LiveThemeEditor& e) { return e.stack == widget; });
}

void unregisterSwatchContainer(GtkWidget* widget, gpointer) {
    gLiveSwatchContainers.erase(
            std::remove_if(gLiveSwatchContainers.begin(), gLiveSwatchContainers.end(),
                           [widget](const LiveSwatchContainer& entry) { return entry.box == widget; }),
            gLiveSwatchContainers.end());
}

void unregisterThemeMenuRow(GtkWidget* widget, gpointer) {
    gLiveThemeMenuRows.erase(
            std::remove_if(gLiveThemeMenuRows.begin(), gLiveThemeMenuRows.end(),
                           [widget](const LiveThemeMenuRow& entry) { return entry.button == widget; }),
            gLiveThemeMenuRows.end());
}

xoj::util::GObjectSPtr<GdkPixbuf> renderThemeSwatchPixbuf(const PdfThemeDefinition& def, int size) {
    xoj::util::CairoSurfaceSPtr surf(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size), xoj::util::adopt);
    xoj::util::CairoSPtr cr(cairo_create(surf.get()), xoj::util::adopt);

    const double mid = 0.5 * size;
    const double r = mid - 1.5;

    // Clip to outer circle
    cairo_save(cr.get());
    cairo_arc(cr.get(), mid, mid, r, 0, 2 * M_PI);
    cairo_clip(cr.get());

    // Base fill: theme background color
    Util::cairo_set_source_rgbi(cr.get(), def.bg, 1.0);
    cairo_paint(cr.get());

    // Characteristic accent diagonal slice (bottom-right half) using theme border/accent color
    Util::cairo_set_source_rgbi(cr.get(), def.borderColor, 0.95);
    cairo_move_to(cr.get(), size, 0);
    cairo_line_to(cr.get(), size, size);
    cairo_line_to(cr.get(), 0, size);
    cairo_close_path(cr.get());
    cairo_fill(cr.get());

    // Crisp top-left highlight ink dot showing foreground contrast
    Util::cairo_set_source_rgbi(cr.get(), def.fg, 1.0);
    cairo_arc(cr.get(), mid - r * 0.24, mid - r * 0.24, r * 0.30, 0, 2 * M_PI);
    cairo_fill(cr.get());
    cairo_restore(cr.get());

    // Subtle crisp rim
    cairo_arc(cr.get(), mid, mid, r, 0, 2 * M_PI);
    cairo_set_source_rgba(cr.get(), def.isDark ? 1.0 : 0.0, def.isDark ? 1.0 : 0.0, def.isDark ? 1.0 : 0.0, 0.38);
    cairo_set_line_width(cr.get(), 1.3);
    cairo_stroke(cr.get());

    return xoj::util::GObjectSPtr<GdkPixbuf>(gdk_pixbuf_get_from_surface(surf.get(), 0, 0, size, size),
                                             xoj::util::adopt);
}

GtkWidget* createThemeSwatchImage(const PdfThemeDefinition& def, int size) {
    auto pb = renderThemeSwatchPixbuf(def, size);
    GtkWidget* img = gtk_image_new_from_pixbuf(pb.get());
    gtk_widget_show(img);
    return img;
}

GtkWidget* createColorImage(Color color, int size) {
    xoj::util::CairoSurfaceSPtr surf(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size), xoj::util::adopt);
    xoj::util::CairoSPtr cr(cairo_create(surf.get()), xoj::util::adopt);
    cairo_arc(cr.get(), 0.5 * size, 0.5 * size, 0.5 * size - 1.5, 0, 2 * M_PI);
    Util::cairo_set_source_rgbi(cr.get(), color, 1.0);
    cairo_fill_preserve(cr.get());
    cairo_set_source_rgba(cr.get(), 0.5, 0.5, 0.5, 0.8);
    cairo_set_line_width(cr.get(), 1.3);
    cairo_stroke(cr.get());
    return gtk_image_new_from_surface(surf.get());
}

struct DragDropData {
    Control* control;
    int slotIndex;  // 0..4
};

struct ApplyThemeClickData {
    Control* control;
    std::string themeId;
    GtkPopover* popover;
};

void attachDragSource(GtkWidget* widget, const PdfThemeDefinition& def, int slotIndex) {
    gtk_drag_source_set(widget, GDK_BUTTON1_MASK, kThemeTarget, 1,
                        static_cast<GdkDragAction>(GDK_ACTION_COPY | GDK_ACTION_MOVE));

    auto* payload = new std::string(slotIndex >= 0 ? ("SLOT:" + std::to_string(slotIndex) + ":" + def.id) : def.id);
    g_signal_connect_data(
            widget, "drag-data-get",
            G_CALLBACK(+[](GtkWidget*, GdkDragContext*, GtkSelectionData* data, guint info, guint, gpointer d) {
                if (info == kDragInfoThemeId) {
                    const auto* str = static_cast<std::string*>(d);
                    gtk_selection_data_set(data, gtk_selection_data_get_target(data), 8,
                                           reinterpret_cast<const guchar*>(str->c_str()),
                                           static_cast<gint>(str->size()));
                }
            }),
            payload, [](gpointer d, GClosure*) { delete static_cast<std::string*>(d); }, GConnectFlags(0));

    auto* iconId = new std::string(def.id);
    g_signal_connect_data(
            widget, "drag-begin",
            G_CALLBACK(+[](GtkWidget*, GdkDragContext* ctx, gpointer d) {
                const auto& dDef = PdfThemeRegistry::findById(*static_cast<std::string*>(d));
                auto pb = renderThemeSwatchPixbuf(dDef, 26);
                gtk_drag_set_icon_pixbuf(ctx, pb.get(), 13, 13);
            }),
            iconId, [](gpointer d, GClosure*) { delete static_cast<std::string*>(d); }, GConnectFlags(0));
}

void attachSlotDropTarget(GtkWidget* widget, Control* control, size_t targetSlotIdx) {
    gtk_drag_dest_set(widget, GTK_DEST_DEFAULT_ALL, kThemeTarget, 1,
                      static_cast<GdkDragAction>(GDK_ACTION_COPY | GDK_ACTION_MOVE));

    g_signal_connect(widget, "drag-motion",
                     G_CALLBACK(+[](GtkWidget* w, GdkDragContext*, gint, gint, guint) -> gboolean {
                         gtk_style_context_add_class(gtk_widget_get_style_context(w), "drag-hover");
                         return TRUE;
                     }),
                     nullptr);

    g_signal_connect(widget, "drag-leave",
                     G_CALLBACK(+[](GtkWidget* w, GdkDragContext*, guint) {
                         gtk_style_context_remove_class(gtk_widget_get_style_context(w), "drag-hover");
                     }),
                     nullptr);

    auto* dropData = new DragDropData{control, static_cast<int>(targetSlotIdx)};
    g_signal_connect_data(
            widget, "drag-data-received",
            G_CALLBACK(+[](GtkWidget* w, GdkDragContext* ctx, gint, gint, GtkSelectionData* sel, guint info, guint time,
                           gpointer d) {
                gtk_style_context_remove_class(gtk_widget_get_style_context(w), "drag-hover");
                auto* dd = static_cast<DragDropData*>(d);
                if (info != kDragInfoThemeId || !sel || gtk_selection_data_get_length(sel) <= 0) {
                    gtk_drag_finish(ctx, FALSE, FALSE, time);
                    return;
                }
                const auto* raw = reinterpret_cast<const char*>(gtk_selection_data_get_data(sel));
                const int len = gtk_selection_data_get_length(sel);
                std::string str(raw, static_cast<size_t>(len));

                const size_t dstSlot = static_cast<size_t>(dd->slotIndex);
                Control* ctrl = dd->control;
                if (str.rfind("SLOT:", 0) == 0) {
                    const size_t colon2 = str.find(':', 5);
                    if (colon2 != std::string::npos) {
                        const size_t srcSlot = static_cast<size_t>(std::stoi(str.substr(5, colon2 - 5)));
                        if (srcSlot != dstSlot && srcSlot < PdfThemeRegistry::kCustomSlotCount) {
                            ctrl->swapQuickPdfThemeSlots(srcSlot, dstSlot);
                        }
                    }
                } else {
                    const auto& def = PdfThemeRegistry::findById(str);
                    if (def.id != "original-white") {
                        ctrl->setQuickPdfThemeSlot(dstSlot, def.id);
                    }
                }
                gtk_drag_finish(ctx, TRUE, FALSE, time);
            }),
            dropData, [](gpointer d, GClosure*) { delete static_cast<DragDropData*>(d); }, GConnectFlags(0));
}

void populateSwatchesBox(GtkWidget* box, Control* control, bool isPopoverSlotsRow) {
    if (!box || !GTK_IS_CONTAINER(box)) {
        return;
    }
    GList* children = gtk_container_get_children(GTK_CONTAINER(box));
    for (GList* it = children; it != nullptr; it = it->next) {
        gtk_widget_destroy(GTK_WIDGET(it->data));
    }
    g_list_free(children);

    const std::string activeId = control->getActivePdfThemeId();
    const auto customSlots = control->getQuickPdfThemeSlots();

    // Fixed Slot 0: Original White
    {
        const auto& def = PdfThemeRegistry::findById("original-white");
        GtkWidget* btn = gtk_button_new();
        gtk_widget_set_can_focus(btn, FALSE);
        gtk_button_set_child(GTK_BUTTON(btn), createThemeSwatchImage(def, 26));
        gtk_style_context_add_class(gtk_widget_get_style_context(btn), "zournal-theme-swatch");
        if (def.id == activeId) {
            gtk_style_context_add_class(gtk_widget_get_style_context(btn), "active-theme");
        }
        std::string tip = isPopoverSlotsRow ? "Slot 0 (Fixed): Original White" :
                                              "Theme: Original White (Fixed Slot 0 • T to cycle)";
        gtk_widget_set_tooltip_text(btn, tip.c_str());

        auto* clickData = new ApplyThemeClickData{control, def.id, nullptr};
        g_signal_connect_data(
                btn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) {
                    auto* cd = static_cast<ApplyThemeClickData*>(d);
                    cd->control->applyPdfTheme(cd->themeId);
                }),
                clickData, [](gpointer d, GClosure*) { delete static_cast<ApplyThemeClickData*>(d); },
                GConnectFlags(0));
        gtk_box_append(GTK_BOX(box), btn);
    }

    // Customizable Slots 1..5 (enlarged 26px characteristic circles + direct drag/drop reorder)
    for (size_t s = 0; s < PdfThemeRegistry::kCustomSlotCount; ++s) {
        const auto& def = PdfThemeRegistry::findById(customSlots[s]);
        GtkWidget* btn = gtk_button_new();
        gtk_widget_set_can_focus(btn, FALSE);
        gtk_button_set_child(GTK_BUTTON(btn), createThemeSwatchImage(def, 26));
        gtk_style_context_add_class(gtk_widget_get_style_context(btn), "zournal-theme-swatch");
        if (def.id == activeId) {
            gtk_style_context_add_class(gtk_widget_get_style_context(btn), "active-theme");
        }
        std::string tip = isPopoverSlotsRow ?
                                  ("Slot " + std::to_string(s + 1) + ": " + def.name +
                                   " (Drop theme here or drag to reorder)") :
                                  ("Theme: " + def.name + " (Slot " + std::to_string(s + 1) +
                                   " • Drag to reorder • T to cycle)");
        gtk_widget_set_tooltip_text(btn, tip.c_str());

        attachDragSource(btn, def, static_cast<int>(s));
        attachSlotDropTarget(btn, control, s);

        auto* clickData = new ApplyThemeClickData{control, def.id, nullptr};
        g_signal_connect_data(
                btn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) {
                    auto* cd = static_cast<ApplyThemeClickData*>(d);
                    cd->control->applyPdfTheme(cd->themeId);
                }),
                clickData, [](gpointer d, GClosure*) { delete static_cast<ApplyThemeClickData*>(d); },
                GConnectFlags(0));
        gtk_box_append(GTK_BOX(box), btn);
    }
    gtk_widget_show_all(box);
}

/// The dialog for a color closes the menu: open it again where it was, for the next color
void reopenThemeEditor(GtkWidget* stack) {
    auto it = std::find_if(gLiveThemeEditors.begin(), gLiveThemeEditors.end(),
                           [stack](const LiveThemeEditor& e) { return e.stack == stack; });
    if (it != gLiveThemeEditors.end()) {
        gtk_stack_set_visible_child_full(GTK_STACK(stack), COLORS_PAGE, GTK_STACK_TRANSITION_TYPE_NONE);
        gtk_popover_popup(GTK_POPOVER(it->popover));
    }
}

/// Fill the submenu of a theme
void populateThemeEditor(const LiveThemeEditor& editor) {
    GList* children = gtk_container_get_children(GTK_CONTAINER(editor.page));
    for (GList* it = children; it != nullptr; it = it->next) {
        gtk_widget_destroy(GTK_WIDGET(it->data));
    }
    g_list_free(children);
    if (editor.themeId.empty()) {
        return;
    }

    const auto& theme = PdfThemeRegistry::findById(editor.themeId);
    auto connect = [](GtkWidget* button, std::function<void()> f) {
        g_signal_connect_data(
                button, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) { (*static_cast<std::function<void()>*>(d))(); }),
                new std::function<void()>(std::move(f)),
                [](gpointer d, GClosure*) { delete static_cast<std::function<void()>*>(d); }, GConnectFlags(0));
    };
    auto addRow = [&](const std::string& markup, GtkWidget* image) {
        GtkWidget* button = gtk_button_new();
        gtk_widget_set_can_focus(button, FALSE);
        gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "zournal-theme-row");
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        if (image) {
            gtk_box_append(GTK_BOX(row), image);
        }
        GtkWidget* label = gtk_label_new(nullptr);
        gtk_label_set_markup(GTK_LABEL(label), markup.c_str());
        gtk_widget_set_halign(label, GTK_ALIGN_START);
        gtk_box_append(GTK_BOX(row), label);
        gtk_button_set_child(GTK_BUTTON(button), row);
        gtk_box_append(GTK_BOX(editor.page), button);
        return button;
    };

    GtkWidget* back = addRow("‹  <b>" + theme.name + "</b>", nullptr);
    gtk_widget_set_tooltip_text(back, _("Back to all themes"));
    connect(back, [stack = editor.stack] {
        gtk_stack_set_visible_child_name(GTK_STACK(stack), THEMES_PAGE);
    });
    gtk_box_append(GTK_BOX(editor.page), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    for (int i = 0; i < static_cast<int>(ThemeColor::COUNT); ++i) {
        const auto which = static_cast<ThemeColor>(i);
        GtkWidget* button = addRow(zournal::themes::getThemeColorName(which),
                                   createColorImage(zournal::themes::getThemeColor(theme, which), 22));
        gtk_style_context_add_class(gtk_widget_get_style_context(button), "zournal-theme-color");
        connect(button, [control = editor.control, stack = editor.stack, id = theme.id, which] {
            control->showThemeColorDialog(id, which, [stack] { reopenThemeEditor(stack); });
        });
    }

    gtk_box_append(GTK_BOX(editor.page), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));
    GtkWidget* restore = gtk_button_new_with_label(_("Restore Defaults"));
    gtk_widget_set_can_focus(restore, FALSE);
    gtk_widget_set_tooltip_text(restore, _("Give this theme its original colors again"));
    gtk_widget_set_sensitive(restore, PdfThemeRegistry::hasCustomColors(theme.id));
    gtk_style_context_add_class(gtk_widget_get_style_context(restore), "zournal-restore-theme");
    connect(restore, [control = editor.control, id = theme.id] { control->restoreThemeColors(id); });
    gtk_box_append(GTK_BOX(editor.page), restore);
    gtk_widget_show_all(editor.page);
}

/// Open the submenu of a theme. The theme is used from then on, so that every change can be seen on the page.
void openThemeEditor(GtkWidget* stack, const std::string& themeId) {
    for (auto& e: gLiveThemeEditors) {
        if (e.stack == stack) {
            e.themeId = themeId;
            Control* control = e.control;
            gtk_stack_set_visible_child_name(GTK_STACK(stack), COLORS_PAGE);
            if (control->getActivePdfThemeId() != themeId) {
                control->applyPdfTheme(themeId);  // Fills the submenu as well
            } else {
                populateThemeEditor(e);
            }
            return;
        }
    }
}

GtkWidget* buildThemesPopover(Control* control) {
    GtkWidget* popover = gtk_popover_new(nullptr);
    gtk_style_context_add_class(gtk_widget_get_style_context(popover), "toolbar");

    GtkWidget* root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(root, 10);
    gtk_widget_set_margin_end(root, 10);
    gtk_widget_set_margin_top(root, 8);
    gtk_widget_set_margin_bottom(root, 8);

    GtkWidget* header = gtk_label_new(nullptr);
    gtk_label_set_markup(GTK_LABEL(header),
                         "<b>Quick Slots</b>  <small>(Drag any theme below onto a slot, or reorder)</small>");
    gtk_widget_set_halign(header, GTK_ALIGN_START);
    gtk_widget_set_hexpand(header, TRUE);

    GtkWidget* restoreSlots = gtk_button_new_with_label(_("Restore Defaults"));
    gtk_widget_set_can_focus(restoreSlots, FALSE);
    gtk_widget_set_tooltip_text(restoreSlots, _("Put the original themes in the quick slots again"));
    gtk_style_context_add_class(gtk_widget_get_style_context(restoreSlots), "zournal-restore-slots");
    g_signal_connect(restoreSlots, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         static_cast<Control*>(d)->restoreQuickPdfThemeSlots();
                     }),
                     control);

    GtkWidget* headerRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_append(GTK_BOX(headerRow), header);
    gtk_box_append(GTK_BOX(headerRow), restoreSlots);
    gtk_box_append(GTK_BOX(root), headerRow);

    // The list of the themes, and the submenu of one of them
    GtkWidget* stack = gtk_stack_new();
    gtk_stack_set_vhomogeneous(GTK_STACK(stack), FALSE);
    gtk_stack_set_transition_type(GTK_STACK(stack), GTK_STACK_TRANSITION_TYPE_SLIDE_LEFT_RIGHT);
    GtkWidget* colorsPage = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gLiveThemeEditors.push_back(LiveThemeEditor{popover, stack, colorsPage, restoreSlots, control, {}});
    g_signal_connect(stack, "destroy", G_CALLBACK(unregisterThemeEditor), nullptr);

    GtkWidget* slotsRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_set_halign(slotsRow, GTK_ALIGN_CENTER);
    gtk_widget_set_margin_top(slotsRow, 2);
    gtk_widget_set_margin_bottom(slotsRow, 4);
    gtk_box_append(GTK_BOX(root), slotsRow);

    gLiveSwatchContainers.push_back(LiveSwatchContainer{slotsRow, control, true});
    g_signal_connect(slotsRow, "destroy", G_CALLBACK(unregisterSwatchContainer), nullptr);
    g_signal_connect(popover, "closed", G_CALLBACK(+[](GtkPopover*, gpointer d) {
                         gtk_stack_set_visible_child_name(GTK_STACK(d), THEMES_PAGE);
                     }),
                     stack);
    g_signal_connect(popover, "show", G_CALLBACK(+[](GtkWidget*, gpointer d) {
                         auto* ctrl = static_cast<Control*>(d);
                         ThemeSwitcherItem::refreshAllWidgets(ctrl);
                     }),
                     control);
    populateSwatchesBox(slotsRow, control, true);

    GtkWidget* sep = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(root), sep);

    GtkWidget* scrolled = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scrolled), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(scrolled), 320);
    gtk_scrolled_window_set_min_content_width(GTK_SCROLLED_WINDOW(scrolled), 300);

    GtkWidget* listBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    const std::string activeId = control->getActivePdfThemeId();
    std::string lastCategory;

    for (const auto& theme: PdfThemeRegistry::allThemes()) {
        if (theme.category != lastCategory) {
            lastCategory = theme.category;
            GtkWidget* catLbl = gtk_label_new(nullptr);
            std::string markup = "<small><b>" + lastCategory + "</b></small>";
            gtk_label_set_markup(GTK_LABEL(catLbl), markup.c_str());
            gtk_widget_set_halign(catLbl, GTK_ALIGN_START);
            gtk_widget_set_margin_top(catLbl, 4);
            gtk_box_append(GTK_BOX(listBox), catLbl);
        }

        GtkWidget* applyBtn = gtk_button_new();
        gtk_widget_set_hexpand(applyBtn, TRUE);
        gtk_widget_set_can_focus(applyBtn, FALSE);
        gtk_button_set_relief(GTK_BUTTON(applyBtn), GTK_RELIEF_NONE);
        gtk_style_context_add_class(gtk_widget_get_style_context(applyBtn), "zournal-theme-row");
        if (theme.id == activeId) {
            gtk_style_context_add_class(gtk_widget_get_style_context(applyBtn), "active-theme-row");
        }
        GtkWidget* btnBox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
        GtkWidget* swatch = createThemeSwatchImage(theme, 22);
        gtk_box_append(GTK_BOX(btnBox), swatch);
        std::string labelTxt = theme.name;
        if (theme.id == activeId) {
            labelTxt += "  ✓";
        }
        GtkWidget* nameLbl = gtk_label_new(labelTxt.c_str());
        gtk_widget_set_halign(nameLbl, GTK_ALIGN_START);
        gtk_widget_set_hexpand(nameLbl, TRUE);
        gtk_box_append(GTK_BOX(btnBox), nameLbl);

        if (theme.id != "original-white") {
            GtkWidget* handle = gtk_label_new("⠿");
            gtk_widget_set_opacity(handle, 0.55);
            gtk_box_append(GTK_BOX(btnBox), handle);
        }

        gtk_button_set_child(GTK_BUTTON(applyBtn), btnBox);

        gLiveThemeMenuRows.push_back(
                LiveThemeMenuRow{applyBtn, GTK_LABEL(nameLbl), GTK_IMAGE(swatch), control, theme.id, theme.name});
        g_signal_connect(applyBtn, "destroy", G_CALLBACK(unregisterThemeMenuRow), nullptr);

        if (theme.id != "original-white") {
            attachDragSource(applyBtn, theme, -1);
            gtk_widget_set_tooltip_text(applyBtn, "Click to apply (menu stays open) • Drag onto quick slots 1–5");
        } else {
            gtk_widget_set_tooltip_text(applyBtn, "Click to apply (Fixed in Slot 0)");
        }

        // Keep the theme popover open when clicking themes so users can rapidly compare them!
        auto* applyData = new ApplyThemeClickData{control, theme.id, nullptr};
        g_signal_connect_data(
                applyBtn, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer d) {
                    auto* data = static_cast<ApplyThemeClickData*>(d);
                    data->control->applyPdfTheme(data->themeId);
                }),
                applyData, [](gpointer d, GClosure*) { delete static_cast<ApplyThemeClickData*>(d); },
                GConnectFlags(0));

        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        gtk_box_append(GTK_BOX(row), applyBtn);
        if (theme.id != "original-white") {
            GtkWidget* editBtn = gtk_button_new_with_label("›");
            gtk_widget_set_can_focus(editBtn, FALSE);
            gtk_button_set_relief(GTK_BUTTON(editBtn), GTK_RELIEF_NONE);
            gtk_widget_set_tooltip_text(editBtn, _("Use this theme and edit its colors"));
            gtk_style_context_add_class(gtk_widget_get_style_context(editBtn), "zournal-theme-row");
            gtk_style_context_add_class(gtk_widget_get_style_context(editBtn), "zournal-edit-theme");
            gtk_widget_set_name(editBtn, theme.id.c_str());
            g_signal_connect(editBtn, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer d) {
                                 openThemeEditor(GTK_WIDGET(d), gtk_widget_get_name(GTK_WIDGET(b)));
                             }),
                             stack);
            gtk_box_append(GTK_BOX(row), editBtn);
        }
        gtk_box_append(GTK_BOX(listBox), row);
    }

    gtk_container_add(GTK_CONTAINER(scrolled), listBox);
    gtk_stack_add_named(GTK_STACK(stack), scrolled, THEMES_PAGE);
    gtk_stack_add_named(GTK_STACK(stack), colorsPage, COLORS_PAGE);
    gtk_box_append(GTK_BOX(root), stack);
    gtk_container_add(GTK_CONTAINER(popover), root);
    gtk_widget_show_all(root);
    return popover;
}

}  // namespace

ThemeSwitcherItem::ThemeSwitcherItem(Control* control):
        AbstractToolItem("THEME_SWITCHER", Category::COLORS), control(control) {}

void ThemeSwitcherItem::refreshAllWidgets(Control* control) {
    for (const auto& entry: gLiveSwatchContainers) {
        if (entry.control == control && entry.box && GTK_IS_CONTAINER(entry.box)) {
            populateSwatchesBox(entry.box, control, entry.isPopoverSlotsRow);
        }
    }
    const std::string activeId = control ? control->getActivePdfThemeId() : std::string();
    for (const auto& row: gLiveThemeMenuRows) {
        if (row.control == control && row.button && GTK_IS_WIDGET(row.button)) {
            const bool isActive = (row.themeId == activeId);
            GtkStyleContext* sc = gtk_widget_get_style_context(row.button);
            if (isActive) {
                gtk_style_context_add_class(sc, "active-theme-row");
            } else {
                gtk_style_context_remove_class(sc, "active-theme-row");
            }
            if (row.swatch && GTK_IS_IMAGE(row.swatch)) {
                gtk_image_set_from_pixbuf(row.swatch,
                                          renderThemeSwatchPixbuf(PdfThemeRegistry::findById(row.themeId), 22).get());
            }
            if (row.label && GTK_IS_LABEL(row.label)) {
                std::string txt = row.themeName + (isActive ? "  ✓" : "");
                gtk_label_set_text(row.label, txt.c_str());
            }
        }
    }
    for (const auto& editor: gLiveThemeEditors) {
        if (editor.control == control) {
            populateThemeEditor(editor);
            gtk_widget_set_sensitive(editor.restoreSlots,
                                     control->getQuickPdfThemeSlots() != PdfThemeRegistry::defaultQuickSlots());
        }
    }
}

auto ThemeSwitcherItem::createItem(bool horizontal) -> xoj::util::WidgetSPtr {
    GtkWidget* box = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 3);
    gtk_style_context_add_class(gtk_widget_get_style_context(box), "zournal-theme-box");

    // Dedicated container for the 6 quick swatches so drag-and-drop refreshes never destroy menuBtn/popover
    GtkWidget* swatchesBox = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 3);
    gLiveSwatchContainers.push_back(LiveSwatchContainer{swatchesBox, control, false});
    g_signal_connect(swatchesBox, "destroy", G_CALLBACK(unregisterSwatchContainer), nullptr);
    populateSwatchesBox(swatchesBox, control, false);
    gtk_box_append(GTK_BOX(box), swatchesBox);

    // "More Themes" drag-and-drop popover trigger
    GtkWidget* menuBtn = gtk_menu_button_new();
    gtk_widget_set_can_focus(menuBtn, FALSE);
    gtk_menu_button_set_direction(GTK_MENU_BUTTON(menuBtn), horizontal ? GTK_ARROW_DOWN : GTK_ARROW_RIGHT);
    gtk_widget_set_tooltip_text(menuBtn, "More PDF Themes — Drag & Drop Quick Slots (T)");
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(menuBtn), buildThemesPopover(control));
    gtk_box_append(GTK_BOX(box), menuBtn);

    GtkToolItem* it = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(it), box);
    return xoj::util::WidgetSPtr(GTK_WIDGET(it), xoj::util::adopt);
}

auto ThemeSwitcherItem::getToolDisplayName() const -> std::string { return _("PDF Themes"); }

auto ThemeSwitcherItem::getNewToolIcon() const -> GtkWidget* {
    return createThemeSwatchImage(PdfThemeRegistry::findById("dracula"), 22);
}
