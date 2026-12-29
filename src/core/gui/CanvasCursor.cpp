#include "CanvasCursor.h"

#include <algorithm>  // for max, clamp
#include <cmath>      // for floor, ceil, M_PI

#include <gdk/gdk.h>  // for gdk_cairo_set_source_rgba

#include "control/themes/PdfThemeRegistry.h"  // for PdfThemeRegistry
#include "util/Color.h"                       // for rgb_to_GdkRGBA

namespace {
constexpr double LINE_WIDTH = 1.25;
constexpr double HALO_WIDTH = 3.25;
constexpr double MIN_RADIUS = 1.5;  ///< Smaller circles cannot be seen

/// The box looks like the one of the LaTeX Workshop PDF Reader
constexpr double BOX_PROPORTION = 0.3;
constexpr double MIN_BOX_WIDTH = 5;
constexpr double MAX_BOX_WIDTH = 14;
constexpr double BOX_CORNER = 2;
constexpr double BOX_OPACITY = 0.72;
}  // namespace

CanvasCursor::CanvasCursor(GtkWidget* canvas, GtkAdjustment* horizontal, GtkAdjustment* vertical):
        canvas(canvas), adjustments{horizontal, vertical} {
    for (size_t i = 0; i < 2; i++) {
        g_object_ref(this->adjustments[i]);
        this->scroll[i] = gtk_adjustment_get_value(this->adjustments[i]);
        this->signals[i] = g_signal_connect(this->adjustments[i], "value-changed",
                                            G_CALLBACK(+[](GtkAdjustment*, gpointer d) {
                                                auto* self = static_cast<CanvasCursor*>(d);
                                                self->queueDraw();
                                                for (size_t j = 0; j < 2; j++) {
                                                    self->scroll[j] = gtk_adjustment_get_value(self->adjustments[j]);
                                                }
                                                self->queueDraw();
                                            }),
                                            this);
    }
}

CanvasCursor::~CanvasCursor() {
    for (size_t i = 0; i < 2; i++) {
        g_signal_handler_disconnect(this->adjustments[i], this->signals[i]);
        g_object_unref(this->adjustments[i]);
    }
}

void CanvasCursor::setPointer(double x, double y) {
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

void CanvasCursor::pointerLeft() {
    this->queueDraw();
    this->hasPointer = false;
}

void CanvasCursor::showCircle(double radius, bool pressed) {
    const double size = 2 * std::max(radius, MIN_RADIUS);
    this->show({false, size, size, {}, pressed});
}

void CanvasCursor::showBox(double height, Color ink) {
    this->show({true, std::clamp(height * BOX_PROPORTION, MIN_BOX_WIDTH, MAX_BOX_WIDTH), height, ink, false});
}

void CanvasCursor::show(const Look& look) {
    if (this->shown && this->look == look) {
        return;
    }
    this->queueDraw();
    this->shown = true;
    this->look = look;
    this->queueDraw();
}

void CanvasCursor::hide() {
    this->queueDraw();
    this->shown = false;
}

void CanvasCursor::queueDraw() const {
    if (!this->isVisible()) {
        return;
    }
    const double left = std::floor(this->x + this->scroll[0] - this->look.width / 2 - HALO_WIDTH);
    const double top = std::floor(this->y + this->scroll[1] - this->look.height / 2 - HALO_WIDTH);
    gtk_widget_queue_draw_area(this->canvas, static_cast<int>(left), static_cast<int>(top),
                               static_cast<int>(std::ceil(this->look.width + 2 * HALO_WIDTH)) + 2,
                               static_cast<int>(std::ceil(this->look.height + 2 * HALO_WIDTH)) + 2);
}

void CanvasCursor::paint(cairo_t* cr) const {
    if (!this->isVisible()) {
        return;
    }
    const auto& theme = zournal::themes::PdfThemeRegistry::getActiveScreenTheme();
    auto line = Util::rgb_to_GdkRGBA(theme.fg);
    auto halo = Util::rgb_to_GdkRGBA(theme.bg);
    auto fill = line;
    halo.alpha = 0.85;
    fill.alpha = this->look.pressed ? 0.2 : 0.08;
    if (this->look.box) {
        fill = Util::rgb_to_GdkRGBA(this->look.ink);
        fill.alpha = BOX_OPACITY;
        line.alpha = 0.85;
    }

    cairo_save(cr);
    cairo_set_antialias(cr, CAIRO_ANTIALIAS_BEST);
    cairo_new_path(cr);
    cairo_translate(cr, this->x + this->scroll[0], this->y + this->scroll[1]);
    // The outer edge of the line is the edge of the eraser, or of what the highlighter covers
    const double right = std::max(this->look.width - LINE_WIDTH, 1.0) / 2;
    const double bottom = std::max(this->look.height - LINE_WIDTH, 1.0) / 2;
    if (this->look.box) {
        const double r = std::min(BOX_CORNER, right);
        cairo_arc(cr, right - r, r - bottom, r, -M_PI / 2, 0);
        cairo_arc(cr, right - r, bottom - r, r, 0, M_PI / 2);
        cairo_arc(cr, r - right, bottom - r, r, M_PI / 2, M_PI);
        cairo_arc(cr, r - right, r - bottom, r, M_PI, 3 * M_PI / 2);
        cairo_close_path(cr);
        // Behind the ink, so that it does not cover it
        gdk_cairo_set_source_rgba(cr, &halo);
        cairo_set_line_width(cr, HALO_WIDTH);
        cairo_stroke_preserve(cr);
        gdk_cairo_set_source_rgba(cr, &fill);
        cairo_fill_preserve(cr);
    } else {
        cairo_arc(cr, 0, 0, right, 0, 2 * M_PI);
        gdk_cairo_set_source_rgba(cr, &fill);
        cairo_fill_preserve(cr);
        gdk_cairo_set_source_rgba(cr, &halo);
        cairo_set_line_width(cr, HALO_WIDTH);
        cairo_stroke_preserve(cr);
    }
    gdk_cairo_set_source_rgba(cr, &line);
    cairo_set_line_width(cr, LINE_WIDTH);
    cairo_stroke(cr);
    cairo_restore(cr);
}
