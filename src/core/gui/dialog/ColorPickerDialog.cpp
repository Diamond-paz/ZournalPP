#include "ColorPickerDialog.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstring>
#include <utility>

#include <gdk/gdkkeysyms.h>

#include "gui/Win32ScreenEyedropper.h"
#include "gui/toolbarMenubar/icon/ColorIcon.h"
#include "util/PopupWindowWrapper.h"
#include "util/gtk4_helper.h"
#include "util/i18n.h"
#include "util/raii/CairoWrappers.h"
#include "util/raii/GObjectSPtr.h"

namespace zournal {

namespace {
// All in pixels
constexpr int PLANE_WIDTH = 300;
constexpr int PLANE_HEIGHT = 220;
constexpr int HUE_WIDTH = 26;
constexpr int PREVIEW_HEIGHT = 74;
constexpr double MARGIN = 7;  ///< Around the areas, so that the marker is not cut off
constexpr double PI = 3.14159265358979323846;
constexpr std::array<double, 4> FIELD_MAX = {360, 100, 100, 100};

struct Box {
    double x, y, width, height;
};
Box innerBox(GtkWidget* area) {
    return {MARGIN, MARGIN, std::max(gtk_widget_get_allocated_width(area) - 2 * MARGIN, 1.0),
            std::max(gtk_widget_get_allocated_height(area) - 2 * MARGIN, 1.0)};
}

void drawFrame(cairo_t* cr, const Box& b, bool focus) {
    cairo_rectangle(cr, b.x - 0.5, b.y - 0.5, b.width + 1, b.height + 1);
    cairo_set_source_rgba(cr, 0.5, 0.5, 0.5, 0.8);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
    if (focus) {
        cairo_rectangle(cr, b.x - 3, b.y - 3, b.width + 6, b.height + 6);
        cairo_set_source_rgba(cr, 0.35, 0.65, 1, 0.9);
        cairo_set_line_width(cr, 2);
        cairo_stroke(cr);
    }
}

/// Visible on every color
void strokeTwice(cairo_t* cr) {
    cairo_set_line_width(cr, 4);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_stroke_preserve(cr);
    cairo_set_line_width(cr, 2);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_stroke(cr);
}

void drawCheckerboard(cairo_t* cr, const Box& b) {
    constexpr double SIZE = 7;
    cairo_save(cr);
    cairo_rectangle(cr, b.x, b.y, b.width, b.height);
    cairo_clip(cr);
    cairo_set_source_rgb(cr, 0.95, 0.95, 0.95);
    cairo_paint(cr);
    cairo_set_source_rgb(cr, 0.7, 0.7, 0.7);
    for (int row = 0; row * SIZE < b.height; ++row) {
        for (int column = row % 2; column * SIZE < b.width; column += 2) {
            cairo_rectangle(cr, b.x + column * SIZE, b.y + row * SIZE, SIZE, SIZE);
        }
    }
    cairo_fill(cr);
    cairo_restore(cr);
}

std::optional<double> parseNumber(const char* text, double max) {
    while (g_ascii_isspace(*text)) {
        ++text;
    }
    double value = 0;
    const char* end = text + std::strlen(text);
    const auto [rest, error] = std::from_chars(text, end, value);
    if (error != std::errc() || std::any_of(rest, end, [](char c) { return !g_ascii_isspace(c); }) ||
        !std::isfinite(value) || value < 0 || value > max) {
        return std::nullopt;
    }
    return value;
}
}  // namespace

ColorPickerDialog::ColorPickerDialog(Options opts, std::function<void(Response, Color)> callback):
        options(std::move(opts)), answer(std::move(callback)), color(options.color) {
    if (!options.hasAlpha) {
        color.alpha = 0xff;
        options.color.alpha = 0xff;
    }
    hsv = HsvColor::from(color);

    window.reset(GTK_WINDOW(gtk_dialog_new()));
    auto* dialog = GTK_DIALOG(window.get());
    gtk_window_set_title(window.get(), options.title.c_str());
    gtk_window_set_resizable(window.get(), false);
    gtk_widget_set_name(GTK_WIDGET(dialog), "zournal-color-picker");
    if (options.canRestore) {
        GtkWidget* restore = gtk_dialog_add_button(dialog, _("Restore Default"), RESTORE);
        GtkWidget* actions = gtk_widget_get_parent(restore);
        if (GTK_IS_BUTTON_BOX(actions)) {
            gtk_button_box_set_child_secondary(GTK_BUTTON_BOX(actions), restore, true);
        }
    }
    gtk_dialog_add_button(dialog, _("_Cancel"), CANCEL);
    gtk_dialog_add_button(dialog, _("_Select"), SELECT);
    gtk_dialog_set_default_response(dialog, SELECT);

    GtkWidget* content = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(content), 10);
    GtkWidget* top = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 10);
    gtk_box_append(GTK_BOX(top), createAreas());
    gtk_box_append(GTK_BOX(top), createFields());
    gtk_box_append(GTK_BOX(content), top);
    if (!options.swatches.empty()) {
        gtk_box_append(GTK_BOX(content), createSwatches());
    }
    gtk_box_append(GTK_BOX(gtk_dialog_get_content_area(dialog)), content);
    gtk_widget_show_all(content);
    update();
    gtk_widget_grab_focus(plane);

    g_signal_connect(dialog, "response", G_CALLBACK(+[](GtkDialog*, int response, gpointer d) {
                         if (response == GTK_RESPONSE_DELETE_EVENT || response == GTK_RESPONSE_NONE) {
                             return;  // The PopupWindowWrapper deletes this, see the destructor
                         }
                         auto* self = static_cast<ColorPickerDialog*>(d);
                         self->giveAnswer(static_cast<Response>(response));
                         gtk_window_close(self->window.get());
                     }),
                     this);
}

ColorPickerDialog::~ColorPickerDialog() {
    giveAnswer(CANCEL);  // Closed with Esc or the title bar
    // The fields change their values while they are destroyed
    updating = true;
}

void ColorPickerDialog::giveAnswer(Response response) {
    if (auto callback = std::exchange(answer, nullptr)) {
        callback(response, color);
    }
}

GtkWidget* ColorPickerDialog::createArea(const char* name, int width, int height, const char* tooltip) {
    GtkWidget* area = gtk_drawing_area_new();
    gtk_widget_set_name(area, name);
    gtk_widget_set_size_request(area, width + static_cast<int>(2 * MARGIN), height + static_cast<int>(2 * MARGIN));
    gtk_widget_set_tooltip_text(area, tooltip);
    gtk_widget_set_can_focus(area, true);
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_BUTTON1_MOTION_MASK |
                                        GDK_KEY_PRESS_MASK | GDK_FOCUS_CHANGE_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(+[](GtkWidget* w, cairo_t* cr, gpointer d) -> gboolean {
                         const auto* self = static_cast<ColorPickerDialog*>(d);
                         w == self->plane ? self->drawPlane(cr) : self->drawHue(cr);
                         return true;
                     }),
                     this);
    g_signal_connect(area, "button-press-event",
                     G_CALLBACK(+[](GtkWidget* w, GdkEventButton* e, gpointer d) -> gboolean {
                         if (e->button == GDK_BUTTON_PRIMARY && e->type == GDK_BUTTON_PRESS) {
                             gtk_widget_grab_focus(w);
                             static_cast<ColorPickerDialog*>(d)->dragTo(w, e->x, e->y);
                         }
                         return true;
                     }),
                     this);
    g_signal_connect(area, "motion-notify-event",
                     G_CALLBACK(+[](GtkWidget* w, GdkEventMotion* e, gpointer d) -> gboolean {
                         if (e->state & GDK_BUTTON1_MASK) {
                             static_cast<ColorPickerDialog*>(d)->dragTo(w, e->x, e->y);
                         }
                         return true;
                     }),
                     this);
    g_signal_connect(area, "key-press-event", G_CALLBACK(+[](GtkWidget* w, GdkEventKey* e, gpointer d) -> gboolean {
                         return static_cast<ColorPickerDialog*>(d)->onKey(w, e);
                     }),
                     this);
    return area;
}

GtkWidget* ColorPickerDialog::createAreas() {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
    plane = createArea("zournal-color-plane", PLANE_WIDTH, PLANE_HEIGHT,
                       _("Saturation to the right, value upwards. The arrow keys work, too."));
    hue = createArea("zournal-color-hue", HUE_WIDTH, PLANE_HEIGHT, _("Hue. The arrow keys work, too."));
    gtk_box_append(GTK_BOX(row), plane);
    gtk_box_append(GTK_BOX(row), hue);
    return row;
}

GtkWidget* ColorPickerDialog::createFields() {
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);

    preview = gtk_drawing_area_new();
    gtk_widget_set_name(preview, "zournal-color-preview");
    gtk_widget_set_size_request(preview, -1, PREVIEW_HEIGHT);
    gtk_widget_set_tooltip_text(
            preview, options.look ? _("Left: the color as it was. Right: the new one. If it has two parts, the upper "
                                      "left one is the color in the document and the lower right one is what the theme "
                                      "shows.") :
                                    _("Left: the color as it was. Right: the new one."));
    g_signal_connect(preview, "draw", G_CALLBACK(+[](GtkWidget*, cairo_t* cr, gpointer d) -> gboolean {
                         static_cast<ColorPickerDialog*>(d)->drawPreview(cr);
                         return true;
                     }),
                     this);
    gtk_box_append(GTK_BOX(box), preview);

    GtkWidget* grid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(grid), 4);
    gtk_grid_set_column_spacing(GTK_GRID(grid), 6);
    auto addRow = [&, row = 0](const char* name, GtkWidget* field, const char* unit) mutable {
        GtkWidget* label = gtk_label_new_with_mnemonic(name);
        gtk_label_set_mnemonic_widget(GTK_LABEL(label), field);
        gtk_widget_set_halign(label, GTK_ALIGN_START);
        gtk_entry_set_activates_default(GTK_ENTRY(field), true);
        gtk_grid_attach(GTK_GRID(grid), label, 0, row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), field, 1, row, 1, 1);
        gtk_grid_attach(GTK_GRID(grid), gtk_label_new(unit), 2, row, 1, 1);
        ++row;
    };
    constexpr std::array<const char*, FIELD_COUNT> NAMES = {N_("_Hue"), N_("Sa_turation"), N_("_Value"), N_("_Opacity")};
    constexpr std::array<const char*, FIELD_COUNT> IDS = {"zournal-color-h", "zournal-color-s", "zournal-color-v",
                                                         "zournal-color-a"};
    for (int i = 0; i < (options.hasAlpha ? FIELD_COUNT : ALPHA); ++i) {
        fields[i] = gtk_spin_button_new_with_range(0, FIELD_MAX[static_cast<size_t>(i)], 1);
        gtk_widget_set_name(fields[i], IDS[static_cast<size_t>(i)]);
        gtk_spin_button_set_wrap(GTK_SPIN_BUTTON(fields[i]), i == HUE);
        // While somebody types, and with the buttons
        g_signal_connect(fields[i], "changed", G_CALLBACK(+[](GtkEditable* e, gpointer d) {
                             auto* self = static_cast<ColorPickerDialog*>(d);
                             if (self->updating) {
                                 return;
                             }
                             const auto field = static_cast<Field>(
                                     std::find(self->fields, self->fields + FIELD_COUNT, GTK_WIDGET(e)) - self->fields);
                             const double max = FIELD_MAX[static_cast<size_t>(field)];
                             if (const auto value = parseNumber(gtk_entry_get_text(GTK_ENTRY(e)), max)) {
                                 self->setField(field, *value, GTK_WIDGET(e));
                             }
                         }),
                         this);
        addRow(_(NAMES[static_cast<size_t>(i)]), fields[i], i == HUE ? "°" : "%");
    }

    hex = gtk_entry_new();
    gtk_widget_set_name(hex, "zournal-color-hex");
    gtk_entry_set_width_chars(GTK_ENTRY(hex), 8);
    g_signal_connect(hex, "changed", G_CALLBACK(+[](GtkEditable* e, gpointer d) {
                         auto* self = static_cast<ColorPickerDialog*>(d);
                         if (self->updating) {
                             return;
                         }
                         const auto parsed = parseHexString(gtk_entry_get_text(GTK_ENTRY(e)));
                         if (parsed) {
                             const auto alpha = self->color.alpha;
                             self->color = *parsed;
                             self->color.alpha = alpha;
                             self->hsv = HsvColor::from(self->color, self->hsv);
                             self->update(GTK_WIDGET(e));
                         }
                         // Do not choose a color that is not the one in the field
                         auto* style = gtk_widget_get_style_context(GTK_WIDGET(e));
                         parsed ? gtk_style_context_remove_class(style, GTK_STYLE_CLASS_ERROR) :
                                  gtk_style_context_add_class(style, GTK_STYLE_CLASS_ERROR);
                         gtk_dialog_set_response_sensitive(GTK_DIALOG(self->window.get()), SELECT, parsed.has_value());
                     }),
                     this);
    g_signal_connect(hex, "focus-out-event", G_CALLBACK(+[](GtkWidget*, GdkEvent*, gpointer d) -> gboolean {
                         static_cast<ColorPickerDialog*>(d)->update();
                         return false;
                     }),
                     this);
    addRow(_("He_x"), hex, "");
    gtk_box_append(GTK_BOX(box), grid);

    if (win32::hasScreenEyedropper()) {
        GtkWidget* pick = gtk_button_new_with_label(_("Eyedropper"));
        gtk_widget_set_name(pick, "zournal-color-eyedropper");
        gtk_widget_set_tooltip_text(pick, _("Pick a color from anywhere on any monitor (Esc or right-click cancels)"));
        gtk_button_set_image(GTK_BUTTON(pick),
                             gtk_image_new_from_icon_name("color-select-symbolic", GTK_ICON_SIZE_BUTTON));
        gtk_button_set_always_show_image(GTK_BUTTON(pick), true);
        g_signal_connect(pick, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                             auto* self = static_cast<ColorPickerDialog*>(d);
                             if (auto picked = win32::pickColorFromScreen()) {
                                 picked->alpha = self->color.alpha;
                                 self->setColor(*picked);
                             }
                         }),
                         this);
        gtk_box_append(GTK_BOX(box), pick);
    }
    return box;
}

GtkWidget* ColorPickerDialog::createSwatches() {
    GtkWidget* rows = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    for (const auto& colors: options.swatches) {
        GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 2);
        for (const Color c: colors) {
            GtkWidget* button = gtk_button_new();
            gtk_widget_set_name(button, "zournal-color-swatch");
            gtk_button_set_relief(GTK_BUTTON(button), GTK_RELIEF_NONE);
            gtk_button_set_child(GTK_BUTTON(button), ColorIcon::newGtkImage(c, 22, false));
            gtk_widget_set_tooltip_text(button, toHexString(c).c_str());
            g_object_set_data(G_OBJECT(button), "color", GUINT_TO_POINTER(uint32_t(c) & 0xffffffU));
            g_signal_connect(button, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer d) {
                                 auto* self = static_cast<ColorPickerDialog*>(d);
                                 Color chosen(GPOINTER_TO_UINT(g_object_get_data(G_OBJECT(b), "color")));
                                 chosen.alpha = self->color.alpha;
                                 self->setColor(chosen);
                             }),
                             this);
            gtk_box_append(GTK_BOX(row), button);
        }
        gtk_box_append(GTK_BOX(rows), row);
    }
    return rows;
}

void ColorPickerDialog::setColor(Color c) {
    if (!options.hasAlpha) {
        c.alpha = 0xff;
    }
    color = c;
    hsv = HsvColor::from(color, hsv);
    update();
}

void ColorPickerDialog::setHsv(const HsvColor& value) {
    const auto alpha = color.alpha;
    hsv = value;
    color = hsv.toColor();
    color.alpha = alpha;
}

double ColorPickerDialog::getField(Field field) const {
    switch (field) {
        case HUE:
            return hsv.hue;
        case SATURATION:
            return hsv.saturation * 100;
        case VALUE:
            return hsv.value * 100;
        default:
            return color.alpha / 2.55;
    }
}

void ColorPickerDialog::setField(Field field, double value, GtkWidget* typing) {
    if (std::round(getField(field)) == value) {
        return;  // It is only the rounded value that was there already
    }
    HsvColor changed = hsv;
    switch (field) {
        case HUE:
            changed.hue = value;
            break;
        case SATURATION:
            changed.saturation = value / 100;
            break;
        case VALUE:
            changed.value = value / 100;
            break;
        default:
            color.alpha = static_cast<uint8_t>(std::lround(value * 2.55));
            update(typing);
            return;
    }
    setHsv(changed);
    update(typing);
}

void ColorPickerDialog::update(GtkWidget* typing) {
    if (updating) {
        return;
    }
    updating = true;
    for (int i = 0; i < FIELD_COUNT; ++i) {
        if (fields[i] && fields[i] != typing) {
            gtk_spin_button_set_value(GTK_SPIN_BUTTON(fields[i]), std::round(getField(static_cast<Field>(i))));
        }
    }
    if (hex != typing) {
        gtk_entry_set_text(GTK_ENTRY(hex), toHexString(color).c_str());
        gtk_style_context_remove_class(gtk_widget_get_style_context(hex), GTK_STYLE_CLASS_ERROR);
        gtk_dialog_set_response_sensitive(GTK_DIALOG(window.get()), SELECT, true);
    }
    updating = false;
    for (GtkWidget* w: {plane, hue, preview}) {
        gtk_widget_queue_draw(w);
    }
}

void ColorPickerDialog::dragTo(GtkWidget* area, double x, double y) {
    const Box b = innerBox(area);
    const double down = std::clamp((y - b.y) / b.height, 0.0, 1.0);
    HsvColor changed = hsv;
    if (area == hue) {
        changed.hue = 360 * down;
    } else {
        changed.saturation = std::clamp((x - b.x) / b.width, 0.0, 1.0);
        changed.value = 1 - down;
    }
    setHsv(changed);
    update();
}

bool ColorPickerDialog::onKey(GtkWidget* area, const GdkEventKey* event) {
    int right = 0;
    int up = 0;
    switch (event->keyval) {
        case GDK_KEY_Left:
        case GDK_KEY_KP_Left:
            right = -1;
            break;
        case GDK_KEY_Right:
        case GDK_KEY_KP_Right:
            right = 1;
            break;
        case GDK_KEY_Up:
        case GDK_KEY_KP_Up:
            up = 1;
            break;
        case GDK_KEY_Down:
        case GDK_KEY_KP_Down:
            up = -1;
            break;
        default:
            return false;
    }
    const int step = event->state & GDK_SHIFT_MASK ? 10 : 1;
    HsvColor changed = hsv;
    if (area == hue) {
        changed.hue = std::clamp(hsv.hue + (right - up) * step, 0.0, 360.0);  // Upwards in the area, not in the numbers
    } else {
        changed.saturation = std::clamp(hsv.saturation + right * step / 100.0, 0.0, 1.0);
        changed.value = std::clamp(hsv.value + up * step / 100.0, 0.0, 1.0);
    }
    setHsv(changed);
    update();
    return true;
}

void ColorPickerDialog::drawPlane(cairo_t* cr) const {
    const Box b = innerBox(plane);
    const GdkRGBA full = Util::rgb_to_GdkRGBA(HsvColor{hsv.hue, 1, 1}.toColor());
    // White at the left, the pure hue at the right, and black that gets denser downwards
    xoj::util::CairoPatternSPtr across(cairo_pattern_create_linear(b.x, 0, b.x + b.width, 0), xoj::util::adopt);
    cairo_pattern_add_color_stop_rgb(across.get(), 0, 1, 1, 1);
    cairo_pattern_add_color_stop_rgb(across.get(), 1, full.red, full.green, full.blue);
    xoj::util::CairoPatternSPtr down(cairo_pattern_create_linear(0, b.y, 0, b.y + b.height), xoj::util::adopt);
    cairo_pattern_add_color_stop_rgba(down.get(), 0, 0, 0, 0, 0);
    cairo_pattern_add_color_stop_rgba(down.get(), 1, 0, 0, 0, 1);
    for (const auto& gradient: {across, down}) {
        cairo_rectangle(cr, b.x, b.y, b.width, b.height);
        cairo_set_source(cr, gradient.get());
        cairo_fill(cr);
    }
    drawFrame(cr, b, gtk_widget_has_focus(plane));
    cairo_arc(cr, b.x + hsv.saturation * b.width, b.y + (1 - hsv.value) * b.height, 5, 0, 2 * PI);
    strokeTwice(cr);
}

void ColorPickerDialog::drawHue(cairo_t* cr) const {
    const Box b = innerBox(hue);
    xoj::util::CairoPatternSPtr all(cairo_pattern_create_linear(0, b.y, 0, b.y + b.height), xoj::util::adopt);
    for (int i = 0; i <= 6; ++i) {
        const GdkRGBA c = Util::rgb_to_GdkRGBA(HsvColor{60.0 * i, 1, 1}.toColor());
        cairo_pattern_add_color_stop_rgb(all.get(), i / 6.0, c.red, c.green, c.blue);
    }
    cairo_rectangle(cr, b.x, b.y, b.width, b.height);
    cairo_set_source(cr, all.get());
    cairo_fill(cr);
    drawFrame(cr, b, gtk_widget_has_focus(hue));
    const double y = b.y + hsv.hue / 360 * b.height;
    cairo_rectangle(cr, b.x - 2, y - 3, b.width + 4, 6);
    strokeTwice(cr);
}

void ColorPickerDialog::drawPreview(cairo_t* cr) const {
    const double width = gtk_widget_get_allocated_width(preview);
    const double height = gtk_widget_get_allocated_height(preview);
    double x = 0;
    for (const Color c: {options.color, color}) {
        const Box b{x, 0, width / 2, height};
        x += width / 2;
        if (c.alpha != 0xff) {
            drawCheckerboard(cr, b);
        }
        const Look look = options.look ? options.look(c) : Look{c, c, std::nullopt};
        cairo_rectangle(cr, b.x, b.y, b.width, b.height);
        Util::cairo_set_source_argb(cr, look.page.value_or(c));
        cairo_fill(cr);
        if (!look.page) {
            if (look.shown != look.document) {
                cairo_move_to(cr, b.x + b.width, b.y);
                cairo_line_to(cr, b.x + b.width, b.y + b.height);
                cairo_line_to(cr, b.x, b.y + b.height);
                Util::cairo_set_source_rgbi(cr, look.shown);
                cairo_fill(cr);
            }
            continue;
        }
        // The circle of the toolbar, and a line as it will be on the page
        constexpr int SIZE = 40;
        auto icon = ColorIcon::newGdkPixbuf(look.document, SIZE, true,
                                            look.shown != look.document ? std::make_optional(look.shown) : std::nullopt);
        gdk_cairo_set_source_pixbuf(cr, icon.get(), b.x + (b.width - SIZE) / 2, 6);
        cairo_paint(cr);
        Util::cairo_set_source_rgbi(cr, look.shown);
        cairo_set_line_width(cr, 4);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        const double y = b.height - 14;
        cairo_move_to(cr, b.x + 14, y);
        cairo_curve_to(cr, b.x + b.width * 0.4, y - 14, b.x + b.width * 0.6, y + 14, b.x + b.width - 14, y);
        cairo_stroke(cr);
    }
    cairo_rectangle(cr, 0.5, 0.5, width - 1, height - 1);
    cairo_set_source_rgba(cr, 0.5, 0.5, 0.5, 0.8);
    cairo_set_line_width(cr, 1);
    cairo_stroke(cr);
}

void useColorPickerForColorButtons() {
    auto* buttonClass = GTK_BUTTON_CLASS(g_type_class_ref(GTK_TYPE_COLOR_BUTTON));  // Never released: it keeps the change
    buttonClass->clicked = [](GtkButton* button) {
        auto* chooser = GTK_COLOR_CHOOSER(button);
        GdkRGBA current;
        gtk_color_chooser_get_rgba(chooser, &current);
        ColorPickerDialog::Options options{.title = gtk_color_button_get_title(GTK_COLOR_BUTTON(button)),
                                           .color = Util::GdkRGBA_to_argb(current),
                                           .hasAlpha = static_cast<bool>(gtk_color_chooser_get_use_alpha(chooser))};
        xoj::popup::PopupWindowWrapper<ColorPickerDialog> dialog(
                std::move(options), [ref = xoj::util::GObjectSPtr<GtkButton>(button, xoj::util::ref)](
                                            ColorPickerDialog::Response response, Color color) {
                    if (response == ColorPickerDialog::SELECT) {
                        const GdkRGBA rgba = Util::argb_to_GdkRGBA(color);
                        gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(ref.get()), &rgba);
                        g_signal_emit_by_name(ref.get(), "color-set");
                    }
                });
        GtkWidget* top = gtk_widget_get_toplevel(GTK_WIDGET(button));
        dialog.show(GTK_IS_WINDOW(top) ? GTK_WINDOW(top) : nullptr);
    };
}

}  // namespace zournal
