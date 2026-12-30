#include "BezierCurveEditor.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

#include "gui/inputdevices/PenTablet.h"  // for BRUSH_PRESSURE_CURVE_WIDTH
#include "util/gtk4_helper.h"

namespace zournal {

namespace {
// All in pixels
constexpr double GRAB_DISTANCE = 26;
constexpr double REMOVE_DISTANCE = 16;
constexpr double ADD_DISTANCE = 16;  ///< From the curve
constexpr double POINT_SIZE = 8;     ///< Closer to a point than this, a double-click is on the point
constexpr double START_DISTANCE = 4;  ///< Less than this is not meant to move anything
constexpr double PI = 3.14159265358979323846;
}  // namespace

BezierCurveEditor::BezierCurveEditor(std::function<void(const BezierPressureCurve&)> changed):
        PressureDiagram("zournal-bezier-curve",
                        "Drag the points: the pressure of the pen to the right, the width of the line upwards. 100 % "
                        "is the size of the brush. The handles set the direction of the curve and how long it keeps "
                        "it. Both handles of a point turn together, with Alt only one of them. Double-click on the "
                        "curve to add a point, right-click on a point to remove it. Press with the pen on the diagram "
                        "to see its pressure."),
        changed_(std::move(changed)) {
    GtkWidget* row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    btAdd_ = gtk_button_new_with_label("Add Point");
    gtk_widget_set_name(btAdd_, "zournal-bezier-add");
    gtk_widget_set_tooltip_text(btAdd_, "Adds a point where the distance between two points is the largest. The curve "
                                        "keeps its shape. Double-click on the curve to choose the place.");
    btRemove_ = gtk_button_new_with_label("Remove Point");
    gtk_widget_set_name(btRemove_, "zournal-bezier-remove");
    gtk_widget_set_tooltip_text(btRemove_,
                                "Removes the selected point (Delete). The first and the last point always stay.");
    gtk_box_append(GTK_BOX(row), btAdd_);
    gtk_box_append(GTK_BOX(row), btRemove_);
    gtk_container_add(GTK_CONTAINER(box_.get()), row);
    gtk_box_reorder_child(GTK_BOX(box_.get()), row, 2);  // Below the diagram

    g_signal_connect(btAdd_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<BezierCurveEditor*>(d);
                         if (const auto place = self->getFreePlace()) {
                             self->addPoint(*place);
                         }
                     }),
                     this);
    g_signal_connect(btRemove_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<BezierCurveEditor*>(d);
                         self->removePoint(self->selected_.node);
                     }),
                     this);
    showValues();
}

BezierCurveEditor::~BezierCurveEditor() {
    g_signal_handlers_disconnect_by_data(btAdd_, this);
    g_signal_handlers_disconnect_by_data(btRemove_, this);
}

void BezierCurveEditor::setCurve(const BezierPressureCurve& curve) {
    curve_ = curve;
    drag_.reset();
    if (!curve_.has(selected_.node, selected_.part)) {
        selected_ = {};
    }
    // A handle may be higher than the curve gets
    setWide(std::any_of(curve.getNodes().begin(), curve.getNodes().end(), [](const auto& n) {
        return std::max({n.point.line, n.in.line, n.out.line}) > BRUSH_PRESSURE_CURVE_WIDTH;
    }));
    showValues();
}

double BezierCurveEditor::evaluate(double pressure) const { return curve_.evaluate(pressure); }

void BezierCurveEditor::lowerCurve() { change(curve_.withMaxLine(getTop())); }

void BezierCurveEditor::change(const BezierPressureCurve& curve) {
    if (curve == curve_) {
        return;
    }
    curve_ = curve;
    showValues();
    changed_(curve_);
}

void BezierCurveEditor::showValues() {
    const auto& [pen, line] = curve_.get(selected_.node, selected_.part);
    showText((selected_.part == Part::POINT ? "Point " : "Handle of point ") + std::to_string(selected_.node + 1) +
             " of " + std::to_string(curve_.getNodes().size()) + ":  pressure <b>" + std::to_string(std::lround(pen)) +
             " %</b> → width <b>" + std::to_string(std::lround(line)) + " %</b>");
    gtk_widget_set_sensitive(btAdd_, getFreePlace().has_value());
    gtk_widget_set_sensitive(btRemove_, curve_.has(selected_.node, Part::HANDLE_IN) &&
                                                curve_.has(selected_.node, Part::HANDLE_OUT));
}

auto BezierCurveEditor::findItem(double x, double y, double distance, bool onlyPoints) const -> std::optional<Item> {
    std::optional<Item> result;
    for (size_t node = 0; node < curve_.getNodes().size(); ++node) {
        for (Part part: {Part::POINT, Part::HANDLE_IN, Part::HANDLE_OUT}) {
            if (!curve_.has(node, part) || (onlyPoints && part != Part::POINT)) {
                continue;
            }
            const auto& [pen, line] = curve_.get(node, part);
            if (const double d = std::hypot(toX(pen) - x, toY(line) - y); d < distance) {
                distance = d;
                result = {node, part};
            }
        }
    }
    return result;
}

void BezierCurveEditor::moveSelected(const BezierPressureCurve& from, double pen, double line, bool alone) {
    // The values that are shown are the ones that are used
    const CurvePosition to{std::round(pen), std::round(line)};
    change(selected_.part == Part::POINT ? from.withPointAt(selected_.node, to, getTop()) :
                                           from.withHandleAt(selected_.node, selected_.part, to, alone, getTop()));
}

std::optional<double> BezierCurveEditor::getFreePlace() const {
    const auto& nodes = curve_.getNodes();
    size_t widest = 0;
    auto width = [&](size_t i) { return nodes[i + 1].point.pen - nodes[i].point.pen; };
    for (size_t i = 1; i + 1 < nodes.size(); ++i) {
        if (width(i) > width(widest)) {
            widest = i;
        }
    }
    if (nodes.size() == BezierPressureCurve::MAX_POINTS || width(widest) < 2 * BezierPressureCurve::MIN_STEP) {
        return std::nullopt;
    }
    return nodes[widest].point.pen + width(widest) / 2;
}

void BezierCurveEditor::addPoint(double pen) {
    if (const auto curve = curve_.withNewPoint(pen, getTop())) {
        // It is the only one that the old curve does not have
        size_t node = 0;
        while (curve->getNodes()[node].point.pen == curve_.getNodes()[node].point.pen) {
            ++node;
        }
        selected_ = {node, Part::POINT};
        change(*curve);
    }
}

void BezierCurveEditor::removePoint(size_t node) {
    const auto curve = curve_.withoutPoint(node, getTop());
    if (curve != curve_) {
        selected_ = {node - 1, Part::POINT};
        drag_.reset();
        change(curve);
    }
}

bool BezierCurveEditor::onPress(const GdkEventButton& event) {
    if (event.type == GDK_BUTTON_PRESS && event.button == GDK_BUTTON_SECONDARY) {
        if (const auto item = findItem(event.x, event.y, REMOVE_DISTANCE, true)) {
            removePoint(item->node);
        }
        return true;
    }
    if (event.button != GDK_BUTTON_PRIMARY) {
        return false;
    }

    if (event.type == GDK_2BUTTON_PRESS) {
        drag_.reset();
        double distance = ADD_DISTANCE;
        std::optional<double> place;
        for (int pen = 0; pen <= 100; ++pen) {
            const double d = std::hypot(toX(pen) - event.x, toY(100 * evaluate(pen / 100.0)) - event.y);
            if (d < distance) {
                distance = d;
                place = pen;
            }
        }
        if (place && !findItem(event.x, event.y, POINT_SIZE, true)) {
            addPoint(*place);
        }
        return true;
    }

    if (const auto item = findItem(event.x, event.y, GRAB_DISTANCE, false)) {
        selected_ = *item;
        drag_ = Drag{curve_, event.x, event.y};
        showValues();
    }
    return true;
}

void BezierCurveEditor::onDrag(const GdkEventMotion& event) {
    if (!drag_) {
        return;
    }
    const double x = event.x - drag_->x;
    const double y = event.y - drag_->y;
    drag_->moved |= std::hypot(x, y) >= START_DISTANCE;
    if (drag_->moved) {
        const auto& [pen, line] = drag_->curve.get(selected_.node, selected_.part);
        moveSelected(drag_->curve, toPen(toX(pen) + x), toLine(toY(line) + y), event.state & GDK_MOD1_MASK);
    }
}

void BezierCurveEditor::onRelease() { drag_.reset(); }

bool BezierCurveEditor::onKey(guint keyval, guint state) {
    const auto& [pen, line] = curve_.get(selected_.node, selected_.part);
    const bool alone = state & GDK_MOD1_MASK;
    switch (keyval) {
        case GDK_KEY_Up:
            moveSelected(curve_, pen, line + 1, alone);
            return true;
        case GDK_KEY_Down:
            moveSelected(curve_, pen, line - 1, alone);
            return true;
        case GDK_KEY_Left:
            moveSelected(curve_, pen - 1, line, alone);
            return true;
        case GDK_KEY_Right:
            moveSelected(curve_, pen + 1, line, alone);
            return true;
        case GDK_KEY_Delete:
        case GDK_KEY_BackSpace:
            removePoint(selected_.node);
            return true;
        default:
            return false;
    }
}

void BezierCurveEditor::drawPoints(cairo_t* cr) const {
    const size_t count = curve_.getNodes().size();
    auto x = [&](const CurvePosition& p) { return toX(p.pen); };
    auto y = [&](const CurvePosition& p) { return toY(p.line); };

    for (size_t node = 0; node < count; ++node) {
        for (Part part: {Part::HANDLE_IN, Part::HANDLE_OUT}) {
            if (!curve_.has(node, part)) {
                continue;
            }
            const auto& point = curve_.get(node, Part::POINT);
            const auto& handle = curve_.get(node, part);
            setTextColor(cr, node == selected_.node ? 0.7 : 0.35);
            cairo_set_line_width(cr, 1.5);
            cairo_move_to(cr, x(point), y(point));
            cairo_line_to(cr, x(handle), y(handle));
            cairo_stroke(cr);
            cairo_arc(cr, x(handle), y(handle), selected_ == Item{node, part} ? 5.5 : 4, 0, 2 * PI);
            setCurveColor(cr);
            cairo_fill(cr);
        }
    }
    cairo_set_line_width(cr, 2.5);
    for (size_t node = 0; node < count; ++node) {
        const auto& point = curve_.get(node, Part::POINT);
        cairo_arc(cr, x(point), y(point), selected_ == Item{node, Part::POINT} ? 7 : 5.5, 0, 2 * PI);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_fill_preserve(cr);
        setCurveColor(cr);
        cairo_stroke(cr);
    }
}

}  // namespace zournal
