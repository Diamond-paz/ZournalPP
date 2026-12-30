#include "PressureCurveEditor.h"

#include <algorithm>
#include <cmath>
#include <string>
#include <utility>

namespace zournal {

namespace {
constexpr double GRAB_DISTANCE = 26;
constexpr double PI = 3.14159265358979323846;
}  // namespace

PressureCurveEditor::PressureCurveEditor(std::function<void(const PressureCurve&)> changed):
        PressureDiagram("zournal-pressure-curve",
                        "Drag the three points: the pressure of the pen to the right, the width of the line upwards. "
                        "100 % is the size of the brush. Raise the point in the middle to make light strokes thicker. "
                        "Press with the pen on the diagram to see its pressure."),
        changed_(std::move(changed)) {
    showValues();
}

void PressureCurveEditor::setCurve(const PressureCurve& curve) {
    curve_ = curve;
    dragging_ = false;
    setWide(std::any_of(curve.begin(), curve.end(), [](const auto& p) { return p.line > BRUSH_PRESSURE_CURVE_WIDTH; }));
    showValues();
}

double PressureCurveEditor::evaluate(double pressure) const { return evaluatePressureCurve(curve_, pressure); }

void PressureCurveEditor::lowerCurve() {
    PressureCurve curve = curve_;
    for (auto& point: curve) {
        point.line = std::min(point.line, getTop());
    }
    if (curve != curve_) {
        curve_ = curve;
        showValues();
        changed_(curve_);
    }
}

void PressureCurveEditor::showValues() {
    std::string text = "Pressure → width (%):  ";
    for (size_t i = 0; i < curve_.size(); ++i) {
        const std::string value = std::to_string(curve_[i].pen) + " → " + std::to_string(curve_[i].line);
        text += (i ? "   " : "") + (i == selected_ ? "<b>" + value + "</b>" : value);
    }
    showText(text);
}

void PressureCurveEditor::movePoint(size_t index, int pen, int line) {
    PressureCurve curve = curve_;
    curve[index] = {pen, std::min(line, getTop())};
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

bool PressureCurveEditor::onPress(const GdkEventButton& event) {
    if (event.type != GDK_BUTTON_PRESS || event.button != 1) {
        return false;
    }
    double best = GRAB_DISTANCE;
    for (size_t i = 0; i < curve_.size(); ++i) {
        const double distance = std::hypot(toX(curve_[i].pen) - event.x, toY(curve_[i].line) - event.y);
        if (distance < best) {
            best = distance;
            selected_ = i;
            dragging_ = true;
        }
    }
    showValues();
    return true;
}

void PressureCurveEditor::onDrag(const GdkEventMotion& event) {
    if (dragging_) {
        movePoint(selected_, static_cast<int>(std::lround(toPen(event.x))),
                  static_cast<int>(std::lround(toLine(event.y))));
    }
}

void PressureCurveEditor::onRelease() { dragging_ = false; }

bool PressureCurveEditor::onKey(guint keyval, guint) {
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

void PressureCurveEditor::drawPoints(cairo_t* cr) const {
    for (size_t i = 0; i < curve_.size(); ++i) {
        cairo_arc(cr, toX(curve_[i].pen), toY(curve_[i].line), i == selected_ ? 7 : 5.5, 0, 2 * PI);
        cairo_set_source_rgb(cr, 1, 1, 1);
        cairo_fill_preserve(cr);
        setCurveColor(cr);
        cairo_stroke(cr);
    }
}

}  // namespace zournal
