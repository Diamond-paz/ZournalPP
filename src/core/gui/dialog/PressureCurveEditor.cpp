#include "PressureCurveEditor.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "util/gtk4_helper.h"

namespace zournal {

namespace {
constexpr int WIDTH = 360;
constexpr int HEIGHT = 250;
constexpr double MARGIN = 14;
constexpr double GRAB_DISTANCE = 26;
constexpr double PI = 3.14159265358979323846;
}  // namespace

PressureCurveEditor::PressureCurveEditor(std::function<void(const PressureCurve&)> changed):
        changed_(std::move(changed)) {
    box_.reset(gtk_box_new(GTK_ORIENTATION_VERTICAL, 4), xoj::util::refsink);

    GtkWidget* hint = gtk_label_new("Drag the points: pen pressure to the right, line width upwards (the dashed line is the "
                                    "brush size). Raise the left points to make light strokes thicker. Press with the pen "
                                    "on the diagram to see its pressure.");
    gtk_label_set_line_wrap(GTK_LABEL(hint), TRUE);
    gtk_label_set_xalign(GTK_LABEL(hint), 0);
    gtk_label_set_max_width_chars(GTK_LABEL(hint), 50);
    gtk_box_append(GTK_BOX(box_.get()), hint);

    area_ = gtk_drawing_area_new();
    gtk_widget_set_name(area_, "zournal-pressure-curve");
    gtk_widget_set_size_request(area_, WIDTH, HEIGHT);
    gtk_widget_set_halign(area_, GTK_ALIGN_START);
    gtk_widget_set_can_focus(area_, TRUE);
    gtk_widget_add_events(area_, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
                                         GDK_LEAVE_NOTIFY_MASK | GDK_KEY_PRESS_MASK);
    gtk_box_append(GTK_BOX(box_.get()), area_);

    values_ = gtk_label_new(nullptr);
    gtk_label_set_xalign(GTK_LABEL(values_), 0);
    gtk_box_append(GTK_BOX(box_.get()), values_);

    g_signal_connect(area_, "draw", G_CALLBACK(+[](GtkWidget*, cairo_t* cr, gpointer d) -> gboolean {
                         static_cast<PressureCurveEditor*>(d)->draw(cr);
                         return TRUE;
                     }),
                     this);
    auto pointer = +[](GtkWidget*, GdkEvent* e, gpointer d) -> gboolean {
        return static_cast<PressureCurveEditor*>(d)->onPointer(e);
    };
    for (const char* signal: {"button-press-event", "button-release-event", "motion-notify-event", "leave-notify-event"}) {
        g_signal_connect(area_, signal, G_CALLBACK(pointer), this);
    }
    g_signal_connect(area_, "key-press-event", G_CALLBACK(+[](GtkWidget*, GdkEventKey* e, gpointer d) -> gboolean {
                         return static_cast<PressureCurveEditor*>(d)->onKey(e->keyval);
                     }),
                     this);
    showValues();
}

PressureCurveEditor::~PressureCurveEditor() { g_signal_handlers_disconnect_by_data(area_, this); }

void PressureCurveEditor::setCurve(const PressureCurve& curve) {
    curve_ = curve;
    dragging_ = false;
    showValues();
}

void PressureCurveEditor::showValues() {
    std::string text = "Pressure → width (%):  ";
    for (size_t i = 0; i < curve_.size(); ++i) {
        const std::string value = std::to_string(curve_[i].pen) + " → " + std::to_string(curve_[i].line);
        text += (i ? "   " : "") + (i == selected_ ? "<b>" + value + "</b>" : value);
    }
    gtk_label_set_markup(GTK_LABEL(values_), text.c_str());
    gtk_widget_queue_draw(area_);
}

double PressureCurveEditor::toX(double pen) const { return MARGIN + pen / 100.0 * (WIDTH - 2 * MARGIN); }

double PressureCurveEditor::toY(double line) const {
    return HEIGHT - MARGIN - line / MAX_PRESSURE_CURVE_WIDTH * (HEIGHT - 2 * MARGIN);
}

void PressureCurveEditor::movePoint(size_t index, int pen, int line) {
    PressureCurve curve = curve_;
    curve[index] = {pen, line};
    if (index == 0) {
        curve[index].pen = 0;
    } else if (index == curve.size() - 1) {
        curve[index].pen = 100;
    } else {
        curve[index].pen = std::clamp(pen, curve[index - 1].pen + MIN_PRESSURE_CURVE_STEP,
                                      curve[index + 1].pen - MIN_PRESSURE_CURVE_STEP);
    }
    curve = cleanPressureCurve(curve);
    if (curve != curve_) {
        curve_ = curve;
        showValues();
        changed_(curve_);
    }
}

bool PressureCurveEditor::onPointer(GdkEvent* event) {
    double x = 0;
    double y = 0;
    gdk_event_get_coords(event, &x, &y);

    double pressure = 0;
    const bool touches = event->type == GDK_BUTTON_PRESS ||
                         (event->type == GDK_MOTION_NOTIFY && (event->motion.state & GDK_BUTTON1_MASK));
    const auto before = pressure_;
    pressure_.reset();
    if (touches && gdk_event_get_axis(event, GDK_AXIS_PRESSURE, &pressure)) {
        pressure_ = std::clamp(pressure, 0.0, 1.0);
    }
    if (pressure_ != before) {
        gtk_widget_queue_draw(area_);
    }

    switch (event->type) {
        case GDK_BUTTON_PRESS: {
            if (event->button.button != 1) {
                return false;
            }
            gtk_widget_grab_focus(area_);
            double best = GRAB_DISTANCE;
            for (size_t i = 0; i < curve_.size(); ++i) {
                const double distance = std::hypot(toX(curve_[i].pen) - x, toY(curve_[i].line) - y);
                if (distance < best) {
                    best = distance;
                    selected_ = i;
                    dragging_ = true;
                }
            }
            showValues();
            return true;
        }
        case GDK_MOTION_NOTIFY:
            if (dragging_) {
                movePoint(selected_, static_cast<int>(std::lround((x - MARGIN) / (WIDTH - 2 * MARGIN) * 100)),
                          static_cast<int>(std::lround((HEIGHT - MARGIN - y) / (HEIGHT - 2 * MARGIN) *
                                                       MAX_PRESSURE_CURVE_WIDTH)));
            }
            return true;
        case GDK_BUTTON_RELEASE:
            dragging_ = false;
            return true;
        default:
            return false;
    }
}

bool PressureCurveEditor::onKey(guint keyval) {
    const PressurePoint p = curve_[selected_];
    switch (keyval) {
        case GDK_KEY_Up:
            movePoint(selected_, p.pen, p.line + 1);
            return true;
        case GDK_KEY_Down:
            movePoint(selected_, p.pen, p.line - 1);
            return true;
        case GDK_KEY_Left:
            movePoint(selected_, p.pen - 1, p.line);
            return true;
        case GDK_KEY_Right:
            movePoint(selected_, p.pen + 1, p.line);
            return true;
        default:
            return false;
    }
}

void PressureCurveEditor::draw(cairo_t* cr) const {
    GdkRGBA fg;
    GtkStyleContext* style = gtk_widget_get_style_context(area_);
    gtk_style_context_get_color(style, gtk_style_context_get_state(style), &fg);
    auto color = [&](double alpha) { cairo_set_source_rgba(cr, fg.red, fg.green, fg.blue, alpha); };
    auto line = [&](double x1, double y1, double x2, double y2) {
        cairo_move_to(cr, x1, y1);
        cairo_line_to(cr, x2, y2);
        cairo_stroke(cr);
    };

    color(0.05);
    cairo_rectangle(cr, toX(0), toY(MAX_PRESSURE_CURVE_WIDTH), toX(100) - toX(0), toY(0) - toY(MAX_PRESSURE_CURVE_WIDTH));
    cairo_fill(cr);
    cairo_set_line_width(cr, 1);
    color(0.18);
    for (int i = 0; i <= 4; ++i) {
        line(toX(25 * i), toY(0), toX(25 * i), toY(MAX_PRESSURE_CURVE_WIDTH));
    }
    for (int w = 0; w <= MAX_PRESSURE_CURVE_WIDTH; w += 25) {
        line(toX(0), toY(w), toX(100), toY(w));
    }
    // The size of the brush
    const double dashes[] = {6, 4};
    cairo_set_dash(cr, dashes, 2, 0);
    color(0.6);
    line(toX(0), toY(100), toX(100), toY(100));
    cairo_set_dash(cr, nullptr, 0, 0);

    cairo_set_source_rgb(cr, 0.21, 0.52, 0.89);
    cairo_set_line_width(cr, 2.5);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    for (int i = 0; i <= 100; ++i) {
        cairo_line_to(cr, toX(i), toY(100 * evaluatePressureCurve(curve_, i / 100.0)));
    }
    cairo_stroke(cr);

    for (size_t i = 0; i < curve_.size(); ++i) {
        cairo_arc(cr, toX(curve_[i].pen), toY(curve_[i].line), i == selected_ ? 7 : 5.5, 0, 2 * PI);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_fill_preserve(cr);
        cairo_set_source_rgb(cr, 0.21, 0.52, 0.89);
        cairo_stroke(cr);
    }

    if (pressure_) {
        const double x = toX(100 * *pressure_);
        const double y = toY(100 * evaluatePressureCurve(curve_, *pressure_));
        cairo_set_source_rgb(cr, 0.9, 0.3, 0.1);
        cairo_set_line_width(cr, 1.5);
        line(x, toY(0), x, y);
        cairo_arc(cr, x, y, 4, 0, 2 * PI);
        cairo_fill(cr);
    }
}

}  // namespace zournal
