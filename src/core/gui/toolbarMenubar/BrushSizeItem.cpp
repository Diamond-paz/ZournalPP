#include "BrushSizeItem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <span>
#include <string>
#include <utility>
#include <vector>

#include <cairo.h>

#include "control/Control.h"
#include "control/Tool.h"
#include "control/ToolEnums.h"
#include "control/ToolHandler.h"
#include "enums/Action.enum.h"
#include "util/GVariantTemplate.h"
#include "util/GtkUtil.h"
#include "util/gtk4_helper.h"
#include "util/i18n.h"
#include "util/raii/GVariantSPtr.h"

#include "ToolbarTooltipHelper.h"

namespace {

constexpr int PICTURE_SIZE = 24;

/// What the buttons show: the sizes of the active tool, or of the last one that had any
struct Brush {
    ToolType type = TOOL_PEN;
    std::span<const ToolSize> sizes;
    /// The number of the size in use, or the number of sizes if none is
    size_t active = 0;
    std::array<std::string, Tool::toolSizes> tooltips;
};
Brush brush;

/// One button for each size. There are always as many as the most sizes that a tool can have
using Buttons = std::array<GtkWidget*, Tool::toolSizes>;
std::vector<Buttons> liveItems;

/// Draws the size with this number: a dot for the pen, a ring for the eraser and a bar for the highlighter
void drawPicture(GtkWidget* widget, cairo_t* cr, size_t number) {
    if (number >= brush.sizes.size()) {
        return;
    }
    GdkRGBA color;
    GtkStyleContext* style = gtk_widget_get_style_context(widget);
    gtk_style_context_get_color(style, gtk_style_context_get_state(style), &color);
    gdk_cairo_set_source_rgba(cr, &color);
    cairo_translate(cr, gtk_widget_get_allocated_width(widget) / 2.0, gtk_widget_get_allocated_height(widget) / 2.0);

    // Not to scale: the thinnest line would be invisible, the thickest one larger than the button, and three sizes that are
    // close to each other would all look the same
    const double position = static_cast<double>(number) / static_cast<double>(brush.sizes.size() - 1);
    if (brush.type == TOOL_HIGHLIGHTER || brush.type == TOOL_LASER_POINTER_HIGHLIGHTER) {
        const double height = 9 + 11 * position;
        const double width = std::max(4.0, 0.38 * height);
        cairo_rectangle(cr, -width / 2, -height / 2, width, height);
        cairo_fill(cr);
        return;
    }
    const double radius = 1.5 + 7.5 * std::pow(position, 1.15);
    if (brush.type == TOOL_ERASER) {
        cairo_set_line_width(cr, 1.5);
        cairo_arc(cr, 0, 0, radius + 0.75, 0, 2 * M_PI);
        cairo_stroke(cr);
    } else {
        cairo_arc(cr, 0, 0, radius, 0, 2 * M_PI);
        cairo_fill(cr);
    }
}

std::string getSizeName(ToolSize size) {
    switch (size) {
        case TOOL_SIZE_VERY_FINE:
            return _("Very Fine");
        case TOOL_SIZE_FINE:
            return _("Fine");
        case TOOL_SIZE_MEDIUM:
            return _("Medium");
        case TOOL_SIZE_THICK:
            return _("Thick");
        case TOOL_SIZE_VERY_THICK:
            return _("Very Thick");
        default:
            return "";
    }
}

/// The width of a line of this thickness (in points) as text, in millimeters
std::string getWidthText(double thickness) {
    constexpr double MM_PER_POINT = 25.4 / 72;
    const double mm = thickness * MM_PER_POINT;
    std::array<char, 16> number{};
    std::snprintf(number.data(), number.size(), mm < 0.2 ? "%.2f" : "%.1f", mm);
    std::string text = number.data();
    if (text.ends_with(".0") || text.ends_with(",0")) {
        text.resize(text.size() - 2);
    }
    return text + " mm";
}

Brush getBrush(const ToolHandler& tools, ToolType last) {
    const Tool& active = *tools.getActiveTool();
    const bool hasSize = active.hasCapability(TOOL_CAP_SIZE);
    Brush result;
    result.type = hasSize ? active.getSizeType() : last;
    result.sizes = Tool::getSizes(result.type);
    result.active = static_cast<size_t>(std::ranges::find(result.sizes, tools.getSize()) - result.sizes.begin());

    // The eraser reaches that far in each direction, except when it paints white lines
    const bool whiteLines = tools.getEraserType() == ERASER_TYPE_WHITEOUT || (hasSize && isSelectToolType(active.getToolType()));
    const double factor = result.type == TOOL_ERASER && !whiteLines ? 2 : 1;
    for (size_t i = 0; i < result.sizes.size(); ++i) {
        const double thickness = tools.getTool(result.type).getThickness(result.sizes[i]) * factor;
        result.tooltips[i] = zournal::tooltips::formatWithShortcut(
                std::string(_("Brush Size")) + ": " + getSizeName(result.sizes[i]) + ", " + getWidthText(thickness), "B");
    }
    return result;
}

void show(const Buttons& buttons) {
    for (size_t i = 0; i < buttons.size(); ++i) {
        const bool offered = i < brush.sizes.size();
        if (offered) {
            const auto target = xoj::util::makeGVariantSPtr(brush.sizes[i]);
            GVariant* current = gtk_actionable_get_action_target_value(GTK_ACTIONABLE(buttons[i]));
            if (!current || !g_variant_equal(current, target.get())) {
                gtk_actionable_set_action_target_value(GTK_ACTIONABLE(buttons[i]), target.get());
            }
            gtk_widget_set_tooltip_text(buttons[i], brush.tooltips[i].c_str());
        }
        // It keeps its place, so that the buttons after it do not move when the tool changes
        gtk_widget_set_child_visible(buttons[i], offered);
        gtk_widget_queue_draw(buttons[i]);
    }
}

/// The keyboard focus goes along with the size in use, e.g. after the keys P and B, so that never two look chosen
void moveFocus(const Buttons& buttons) {
    if (brush.active < brush.sizes.size() && std::ranges::any_of(buttons, gtk_widget_is_focus)) {
        gtk_widget_grab_focus(buttons[brush.active]);
    }
}

}  // namespace

BrushSizeItem::BrushSizeItem(Control* control): AbstractToolItem("BRUSH_SIZE", Category::TOOLS), control(control) {}

void BrushSizeItem::refreshAllWidgets(const Control* control) {
    const auto before = std::pair(brush.type, brush.active);
    brush = getBrush(*control->getToolHandler(), brush.type);
    std::for_each(liveItems.begin(), liveItems.end(), show);
    if (std::pair(brush.type, brush.active) != before) {
        std::for_each(liveItems.begin(), liveItems.end(), moveFocus);
    }
}

auto BrushSizeItem::createItem(bool horizontal) -> xoj::util::WidgetSPtr {
    brush = getBrush(*control->getToolHandler(), brush.type);
    GtkWidget* box = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_set_name(box, "zournal-brush-sizes");

    Buttons buttons{};
    for (size_t i = 0; i < buttons.size(); ++i) {
        GtkWidget* picture = gtk_drawing_area_new();
        gtk_widget_set_size_request(picture, PICTURE_SIZE, PICTURE_SIZE);
        g_signal_connect(picture, "draw", G_CALLBACK(+[](GtkWidget* w, cairo_t* cr, gpointer number) -> gboolean {
                             drawPicture(w, cr, GPOINTER_TO_SIZE(number));
                             return TRUE;
                         }),
                         GSIZE_TO_POINTER(i));

        GtkWidget* button = gtk_toggle_button_new();
        gtk_widget_set_name(button, "zournal-brush-size");
        gtk_widget_set_can_focus(button, FALSE);
        gtk_button_set_child(GTK_BUTTON(button), picture);
        const ToolSize size = brush.sizes[std::min(i, brush.sizes.size() - 1)];
        gtk_actionable_set_action_name(GTK_ACTIONABLE(button),
                                       (std::string("win.") + Action_toString(Action::TOOL_SIZE)).c_str());
        gtk_actionable_set_action_target_value(GTK_ACTIONABLE(button), xoj::util::makeGVariantSPtr(size).get());
        xoj::util::gtk::setToggleButtonUnreleasable(GTK_TOGGLE_BUTTON(button));
        gtk_box_append(GTK_BOX(box), button);
        buttons[i] = button;
    }
    show(liveItems.emplace_back(buttons));
    g_signal_connect(box, "destroy", G_CALLBACK(+[](GtkWidget*, gpointer button) {
                         std::erase_if(liveItems, [button](const Buttons& b) { return b[0] == button; });
                     }),
                     buttons[0]);

    GtkToolItem* it = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(it), box);
    g_signal_connect_object(it, "toolbar-reconfigured", G_CALLBACK(+[](GtkToolItem* item, gpointer b) {
                                gtk_orientable_set_orientation(GTK_ORIENTABLE(b), gtk_tool_item_get_orientation(item));
                            }),
                            box, GConnectFlags(0));

    // For the menu with the items that do not fit in the toolbar
    GtkWidget* proxy = gtk_menu_item_new_with_label(
            zournal::tooltips::formatWithShortcut(_("Next Brush Size"), "B").c_str());
    g_signal_connect(proxy, "activate",
                     G_CALLBACK(+[](GtkMenuItem*, gpointer d) { static_cast<Control*>(d)->cycleToolSize(); }), control);
    gtk_tool_item_set_proxy_menu_item(it, "", proxy);
    return xoj::util::WidgetSPtr(GTK_WIDGET(it), xoj::util::adopt);
}

auto BrushSizeItem::getToolDisplayName() const -> std::string { return _("Brush Sizes"); }

auto BrushSizeItem::getNewToolIcon() const -> GtkWidget* {
    return gtk_image_new_from_icon_name("xopp-thickness-medium", GTK_ICON_SIZE_LARGE_TOOLBAR);
}
