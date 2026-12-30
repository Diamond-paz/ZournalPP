#include "ColorToolItem.h"

#include <algorithm>
#include <optional>
#include <utility>  // for move

#include "control/Control.h"                    // for Control
#include "control/themes/PdfThemeRegistry.h"    // for PdfThemeRegistry
#include "enums/Action.enum.h"                  // for Action
#include "gui/toolbarMenubar/ToolbarTooltipHelper.h"
#include "gui/toolbarMenubar/icon/ColorIcon.h"  // for ColorIcon
#include "util/GtkUtil.h"                       // for setToggleButtonUnreleasable
#include "util/gtk4_helper.h"                   // for gtk_button_set_child
#include "util/i18n.h"                          // for _

using zournal::themes::PdfThemeRegistry;

ColorToolItem::ColorToolItem(Control* control, NamedColor namedColor):
        AbstractToolItem(std::string("COLOR(") + std::to_string(namedColor.getIndex()) + ")", Category::COLORS),
        control(control),
        namedColor(std::move(namedColor)),
        target(xoj::util::makeGVariantSPtr(this->namedColor.getColor())) {}

ColorToolItem::~ColorToolItem() {
    for (GtkWidget* btn: liveButtons) {
        if (btn) {
            g_signal_handlers_disconnect_by_data(btn, this);
        }
    }
    liveButtons.clear();
}

bool ColorToolItem::isInkSlot() const { return this->namedColor.getIndex() < zournal::themes::INK_SLOT_COUNT; }

std::string ColorToolItem::getTooltip() const {
    std::string tip = zournal::tooltips::formatWithShortcut(this->namedColor.getName(),
                                                            zournal::tooltips::getShortcutForItemId(this->getId()));
    if (isInkSlot()) {
        tip += std::string("\n") + _("Click the selected color to change it. C goes to the next color.");
    }
    return tip;
}

void ColorToolItem::showSlotMenu(GtkWidget* btn, const GdkEvent* event) {
    GtkWidget* menu = gtk_menu_new();
    gtk_menu_attach_to_widget(GTK_MENU(menu), btn, nullptr);
    auto add = [&](const char* label, GCallback callback) {
        GtkWidget* item = gtk_menu_item_new_with_label(label);
        g_signal_connect(item, "activate", callback, this);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), item);
    };
    add(_("Customize Color…"), G_CALLBACK(+[](GtkMenuItem*, gpointer d) {
            auto* self = static_cast<ColorToolItem*>(d);
            self->control->showInkSlotDialog(self->namedColor.getIndex());
        }));
    add(_("Restore Default"), G_CALLBACK(+[](GtkMenuItem*, gpointer d) {
            auto* self = static_cast<ColorToolItem*>(d);
            self->control->resetInkSlotColor(self->namedColor.getIndex());
        }));
    g_signal_connect(menu, "selection-done", G_CALLBACK(+[](GtkWidget* m, gpointer) { gtk_widget_destroy(m); }),
                     nullptr);
    gtk_widget_show_all(menu);
    gtk_menu_popup_at_pointer(GTK_MENU(menu), event);
}

void ColorToolItem::enableCustomizing(GtkWidget* btn) {
    gtk_style_context_add_class(gtk_widget_get_style_context(btn), "zournal-ink-slot");
    g_signal_connect(btn, "button-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, gpointer d) -> gboolean {
                         auto* self = static_cast<ColorToolItem*>(d);
                         if (e->type == GDK_BUTTON_PRESS && e->button == GDK_BUTTON_SECONDARY) {
                             self->showSlotMenu(w, reinterpret_cast<GdkEvent*>(e));
                             return true;
                         }
                         if (e->type == GDK_BUTTON_PRESS) {
                             self->pressedWhileSelected = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w));
                         }
                         return false;
                     }),
                     this);
    g_signal_connect(btn, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<ColorToolItem*>(d);
                         if (std::exchange(self->pressedWhileSelected, false)) {
                             self->control->showInkSlotDialog(self->namedColor.getIndex());
                         }
                     }),
                     this);
}

void ColorToolItem::refreshLiveButtons() {
    const std::string tip = getTooltip();
    for (GtkWidget* btn: liveButtons) {
        if (!btn || !GTK_IS_BUTTON(btn)) {
            continue;
        }
        gtk_actionable_set_action_target_value(GTK_ACTIONABLE(btn), target.get());
        gtk_widget_set_tooltip_text(btn, tip.c_str());
        GtkWidget* icon = getNewToolIcon();
        gtk_widget_show(icon);
        gtk_button_set_child(GTK_BUTTON(btn), icon);
    }
}

auto ColorToolItem::getColor() const -> Color { return this->namedColor.getColor(); }

auto ColorToolItem::createItem(bool) -> xoj::util::WidgetSPtr {
    auto* btn = gtk_toggle_button_new();
    gtk_widget_set_can_focus(btn, false);  // todo(gtk4) not necessary anymore
    auto actionName = std::string("win.") + Action_toString(Action::TOOL_COLOR);
    gtk_actionable_set_action_name(GTK_ACTIONABLE(btn), actionName.data());
    gtk_actionable_set_action_target_value(GTK_ACTIONABLE(btn), target.get());
    xoj::util::gtk::setToggleButtonUnreleasable(GTK_TOGGLE_BUTTON(btn));

    gtk_widget_set_tooltip_text(btn, getTooltip().c_str());
    gtk_button_set_child(GTK_BUTTON(btn), getNewToolIcon());
    if (isInkSlot()) {
        enableCustomizing(btn);
    }

    liveButtons.push_back(btn);
    g_signal_connect(btn, "destroy", G_CALLBACK(+[](GtkWidget* w, gpointer d) {
                         auto* self = static_cast<ColorToolItem*>(d);
                         auto& vec = self->liveButtons;
                         vec.erase(std::remove(vec.begin(), vec.end(), w), vec.end());
                     }),
                     this);


    // For the sake of deprecated GtkToolbar, wrap the button in a GtkToolItem
    // Todo(gtk4): remove
    GtkToolItem* it = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(it), btn);
    /// Makes a proxy item for the toolbar's overflow menu
    auto createProxy = [this]() {
        GtkWidget* proxy = gtk_check_menu_item_new();
        gtk_check_menu_item_set_draw_as_radio(GTK_CHECK_MENU_ITEM(proxy), true);

        auto* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_container_add(GTK_CONTAINER(proxy), box);
        gtk_box_append(GTK_BOX(box), getNewToolIcon());
        gtk_box_append(GTK_BOX(box), gtk_label_new(getToolDisplayName().c_str()));

        gtk_actionable_set_action_name(GTK_ACTIONABLE(proxy),
                                       (std::string("win.") + Action_toString(Action::TOOL_COLOR)).c_str());
        if (target) {
            gtk_actionable_set_action_target_value(GTK_ACTIONABLE(proxy), target.get());
        }
        xoj::util::gtk::fixActionableInitialSensitivity(GTK_ACTIONABLE(proxy));
        return proxy;
    };
    gtk_tool_item_set_proxy_menu_item(it, "", createProxy());
    return xoj::util::WidgetSPtr(GTK_WIDGET(it), xoj::util::adopt);
}

auto ColorToolItem::getToolDisplayName() const -> std::string { return this->namedColor.getName(); }

auto ColorToolItem::getNewToolIcon() const -> GtkWidget* {
    // The circle has the color itself, as it is in the document. The small part has the one that this theme makes of it
    const Color color = this->namedColor.getColor();
    const Color shown = PdfThemeRegistry::getActiveScreenTheme().adaptInkColor(color);
    return ColorIcon::newGtkImage(color, isInkSlot() ? 20 : 16, true,
                                  shown != color ? std::make_optional(shown) : std::nullopt);
}

void ColorToolItem::updateColor(const Palette& palette) {
    namedColor = palette.getColorAt(namedColor.getIndex());
    target = xoj::util::makeGVariantSPtr(namedColor.getColor());
    refreshLiveButtons();
}
