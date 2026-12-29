#include "BrushSizeItem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <vector>

#include <cairo.h>

#include "control/Control.h"
#include "control/ToolEnums.h"
#include "control/ToolHandler.h"
#include "util/gtk4_helper.h"
#include "util/i18n.h"
#include "util/raii/PangoSPtr.h"

#include "ToolbarTooltipHelper.h"

namespace {

constexpr int PICTURE_SIZE = 24;

enum class Picture { NOTHING, DOT, RING, BAR };

/// What the items show
struct Brush {
    Picture picture = Picture::NOTHING;
    ToolSize size = TOOL_SIZE_NONE;
    std::string width = "–";
    std::string description;
};
Brush brush;

struct LiveItem {
    GtkWidget* button = nullptr;
    GtkWidget* picture = nullptr;
    GtkWidget* label = nullptr;
};
std::vector<LiveItem> liveItems;

void drawPicture(GtkWidget* widget, cairo_t* cr) {
    // Not to scale: the thinnest line would be invisible, and the thickest one larger than the item
    constexpr std::array<double, TOOL_SIZE_NONE> DIAMETER = {3, 6, 9.5, 13.5, 18};
    constexpr std::array<double, TOOL_SIZE_NONE> BAR_HEIGHT = {8, 11, 14, 17, 21};
    if (brush.picture == Picture::NOTHING || brush.size >= TOOL_SIZE_NONE) {
        return;
    }
    GdkRGBA color;
    GtkStyleContext* style = gtk_widget_get_style_context(widget);
    gtk_style_context_get_color(style, gtk_style_context_get_state(style), &color);
    gdk_cairo_set_source_rgba(cr, &color);
    cairo_translate(cr, gtk_widget_get_allocated_width(widget) / 2.0, gtk_widget_get_allocated_height(widget) / 2.0);
    if (brush.picture == Picture::BAR) {
        const double height = BAR_HEIGHT[brush.size];
        const double width = std::max(4.0, 0.38 * height);
        cairo_rectangle(cr, -width / 2, -height / 2, width, height);
        cairo_fill(cr);
        return;
    }
    const double radius = DIAMETER[brush.size] / 2;
    if (brush.picture == Picture::RING) {
        cairo_set_line_width(cr, 1.5);
        cairo_arc(cr, 0, 0, radius + 0.75, 0, 2 * M_PI);
        cairo_stroke(cr);
    } else {
        cairo_arc(cr, 0, 0, radius, 0, 2 * M_PI);
        cairo_fill(cr);
    }
}

void show(const LiveItem& item) {
    gtk_label_set_text(GTK_LABEL(item.label), brush.width.c_str());
    gtk_widget_set_tooltip_text(item.button, brush.description.c_str());
    gtk_widget_set_sensitive(item.button, brush.picture != Picture::NOTHING);
    gtk_widget_queue_draw(item.picture);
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

Brush getBrush(const ToolHandler& tools) {
    Brush result;
    result.description = _("Brush Size");
    if (!tools.hasCapability(TOOL_CAP_SIZE) || tools.getSize() >= TOOL_SIZE_NONE) {
        result.description += std::string(": ") + _("this tool has none");
        return result;
    }
    const ToolType type = tools.getToolType();
    result.size = tools.getSize();
    result.picture = type == TOOL_ERASER                                                       ? Picture::RING :
                     type == TOOL_HIGHLIGHTER || type == TOOL_LASER_POINTER_HIGHLIGHTER ? Picture::BAR :
                                                                                                 Picture::DOT;
    constexpr double MM_PER_POINT = 25.4 / 72;
    // The eraser reaches that far in each direction, except when it paints white lines
    const bool radius = type == TOOL_ERASER && tools.getEraserType() != ERASER_TYPE_WHITEOUT;
    const double mm = tools.getThickness() * MM_PER_POINT * (radius ? 2 : 1);
    std::array<char, 16> number{};
    std::snprintf(number.data(), number.size(), mm < 0.2 ? "%.2f" : "%.1f", mm);
    std::string text = number.data();
    if (text.ends_with(".0") || text.ends_with(",0")) {
        text.resize(text.size() - 2);
    }
    result.width = text + " mm";
    result.description =
            zournal::tooltips::formatWithShortcut(result.description + ": " + getSizeName(result.size) + ", " + result.width,
                                                  "B");
    return result;
}

}  // namespace

BrushSizeItem::BrushSizeItem(Control* control): AbstractToolItem("BRUSH_SIZE", Category::TOOLS), control(control) {}

void BrushSizeItem::refreshAllWidgets(const Control* control) {
    brush = getBrush(*control->getToolHandler());
    std::for_each(liveItems.begin(), liveItems.end(), show);
}

auto BrushSizeItem::createItem(bool horizontal) -> xoj::util::WidgetSPtr {
    LiveItem item;
    item.button = gtk_button_new();
    gtk_widget_set_name(item.button, "zournal-brush-size");
    gtk_widget_set_can_focus(item.button, FALSE);

    item.picture = gtk_drawing_area_new();
    gtk_widget_set_size_request(item.picture, PICTURE_SIZE, PICTURE_SIZE);
    g_signal_connect(item.picture, "draw", G_CALLBACK(+[](GtkWidget* w, cairo_t* cr, gpointer) -> gboolean {
                         drawPicture(w, cr);
                         return TRUE;
                     }),
                     nullptr);

    // Small and always of the same width, so that the toolbar does not move when the number changes
    item.label = gtk_label_new(nullptr);
    xoj::util::PangoAttrListSPtr attributes(pango_attr_list_new(), xoj::util::adopt);
    pango_attr_list_insert(attributes.get(), pango_attr_scale_new(0.75));
    gtk_label_set_attributes(GTK_LABEL(item.label), attributes.get());
    gtk_label_set_width_chars(GTK_LABEL(item.label), 7);

    GtkWidget* box = gtk_box_new(horizontal ? GTK_ORIENTATION_HORIZONTAL : GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(box), item.picture);
    gtk_box_append(GTK_BOX(box), item.label);
    gtk_button_set_child(GTK_BUTTON(item.button), box);

    g_signal_connect(item.button, "clicked",
                     G_CALLBACK(+[](GtkButton*, gpointer d) { static_cast<Control*>(d)->cycleToolSize(); }), control);
    g_signal_connect(item.button, "destroy", G_CALLBACK(+[](GtkWidget* button, gpointer) {
                         std::erase_if(liveItems, [button](const LiveItem& i) { return i.button == button; });
                     }),
                     nullptr);
    brush = getBrush(*control->getToolHandler());
    show(liveItems.emplace_back(item));

    GtkToolItem* it = gtk_tool_item_new();
    gtk_container_add(GTK_CONTAINER(it), item.button);
    return xoj::util::WidgetSPtr(GTK_WIDGET(it), xoj::util::adopt);
}

auto BrushSizeItem::getToolDisplayName() const -> std::string { return _("Brush Size"); }

auto BrushSizeItem::getNewToolIcon() const -> GtkWidget* {
    return gtk_image_new_from_icon_name("xopp-thickness-medium", GTK_ICON_SIZE_LARGE_TOOLBAR);
}
