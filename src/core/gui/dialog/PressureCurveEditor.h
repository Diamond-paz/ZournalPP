/*
 * Zournal++ (Xournal++ fork)
 *
 * Shows a pressure curve with five points that can be dragged
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <optional>

#include <gtk/gtk.h>

#include "gui/inputdevices/PenTablet.h"  // for PressureCurve
#include "util/raii/GObjectSPtr.h"       // for WidgetSPtr

namespace zournal {

class PressureCurveEditor {
public:
    /// @param changed Called for each change that the user makes
    explicit PressureCurveEditor(std::function<void(const PressureCurve&)> changed);
    ~PressureCurveEditor();
    PressureCurveEditor(const PressureCurveEditor&) = delete;
    PressureCurveEditor& operator=(const PressureCurveEditor&) = delete;

    GtkWidget* getWidget() const { return box_.get(); }
    const PressureCurve& getCurve() const { return curve_; }
    void setCurve(const PressureCurve& curve);

private:
    void draw(cairo_t* cr) const;
    bool onPointer(GdkEvent* event);
    bool onKey(guint keyval);
    /// Move a point as far as its neighbours allow
    void movePoint(size_t index, int pen, int line);
    void showValues();

    /// Position of a value in the drawing area, and back
    double toX(double pen) const;
    double toY(double line) const;

    xoj::util::WidgetSPtr box_;
    GtkWidget* area_ = nullptr;
    GtkWidget* values_ = nullptr;
    PressureCurve curve_ = STRAIGHT_PRESSURE_CURVE;
    std::function<void(const PressureCurve&)> changed_;
    size_t selected_ = 1;
    bool dragging_ = false;
    std::optional<double> pressure_;  ///< Of the pen that touches the area now
};

}  // namespace zournal
