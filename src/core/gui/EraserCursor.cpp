#include "EraserCursor.h"

#include <algorithm>  // for max
#include <cmath>      // for floor, ceil, M_PI

#include <gdk/gdk.h>  // for gdk_cairo_set_source_rgba

#include "control/themes/PdfThemeRegistry.h"  // for PdfThemeRegistry
#include "util/Color.h"                       // for rgb_to_GdkRGBA

namespace {
constexpr double LINE_WIDTH = 1.25;
constexpr double HALO_WIDTH = 3.25;
constexpr double MIN_RADIUS = 1.5;  ///< Smaller circles cannot be seen
}  // namespace

EraserCursor::EraserCursor(GtkWidget* canvas, GtkAdjustment* horizontal, GtkAdjustment* vertical):
        canvas(canvas), adjustments{horizontal, vertical} {
    for (size_t i = 0; i < 2; i++) {
        g_object_ref(this->adjustments[i]);
        this->scroll[i] = gtk_adjustment_get_value(this->adjustments[i]);
        this->signals[i] = g_signal_connect(this->adjustments[i], "value-changed",
                                            G_CALLBACK(+[](GtkAdjustment*, gpointer d) {
                                                auto* self = static_cast<EraserCursor*>(d);
                                                self->queueDraw();
                                                for (size_t j = 0; j < 2; j++) {
                                                    self->scroll[j] = gtk_adjustment_get_value(self->adjustments[j]);
                                                }
                                                self->queueDraw();
                                            }),
                                            this);
    }
}

EraserCursor::~EraserCursor() {
    for (size_t i = 0; i < 2; i++) {
        g_signal_handler_disconnect(this->adjustments[i], this->signals[i]);
        g_object_unref(this->adjustments[i]);
    }
}

void EraserCursor::setPointer(double x, double y) {
    x -= this->scroll[0];
    y -= this->scroll[1];
    if (this->hasPointer && this->x == x && this->y == y) {
        return;
    }
    this->queueDraw();
    this->hasPointer = true;
    this->x = x;
    this->y = y;
    this->queueDraw();
}

void EraserCursor::pointerLeft() {
    this->queueDraw();
    this->hasPointer = false;
}

void EraserCursor::show(double radius, bool pressed) {
    radius = std::max(radius, MIN_RADIUS);
    if (this->shown && this->radius == radius && this->pressed == pressed) {
        return;
    }
    this->queueDraw();
    this->shown = true;
    this->radius = radius;
    this->pressed = pressed;
    this->queueDraw();
}

void EraserCursor::hide() {
    this->queueDraw();
    this->shown = false;
}

void EraserCursor::queueDraw() const {
    if (!this->isVisible()) {
        return;
    }
    const double extent = this->radius + HALO_WIDTH;
    const double left = std::floor(this->x + this->scroll[0] - extent);
    const double top = std::floor(this->y + this->scroll[1] - extent);
    const int size = static_cast<int>(std::ceil(2 * extent)) + 2;
    gtk_widget_queue_draw_area(this->canvas, static_cast<int>(left), static_cast<int>(top), size, size);
}

void EraserCursor::paint(cairo_t* cr) const {
    if (!this->isVisible()) {
        return;
    }
    const auto& theme = zournal::themes::PdfThemeRegistry::getActiveScreenTheme();
    auto line = Util::rgb_to_GdkRGBA(theme.fg);
    auto halo = Util::rgb_to_GdkRGBA(theme.bg);
    auto fill = line;
    halo.alpha = 0.85;
    fill.alpha = this->pressed ? 0.2 : 0.08;

    cairo_save(cr);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);
    cairo_new_path(cr);
    // The outer edge of the line is the edge of the eraser
    cairo_arc(cr, this->x + this->scroll[0], this->y + this->scroll[1], std::max(this->radius - LINE_WIDTH / 2, 0.5), 0,
              2 * M_PI);
    gdk_cairo_set_source_rgba(cr, &fill);
    cairo_fill_preserve(cr);
    gdk_cairo_set_source_rgba(cr, &halo);
    cairo_set_line_width(cr, HALO_WIDTH);
    cairo_stroke_preserve(cr);
    gdk_cairo_set_source_rgba(cr, &line);
    cairo_set_line_width(cr, LINE_WIDTH);
    cairo_stroke(cr);
    cairo_restore(cr);
}
