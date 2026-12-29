/*
 * Zournal++ (Xournal++ fork)
 *
 * Shows a pressure curve with three points that can be dragged
 *
 * The diagram ends at the size of the brush, which is where the standard curve ends. Lines may also become thicker than the
 * brush, up to MAX_PRESSURE_CURVE_WIDTH. Few people need that, so the diagram only has room for it on request.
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

    /// The diagram goes up to the size of the brush, or beyond it
    void showWideLines(bool wide);
    int getTop() const;

    /// Position of a value in the drawing area
    double toX(double pen) const;
    double toY(double line) const;

    xoj::util::WidgetSPtr box_;
    GtkWidget* area_ = nullptr;
    GtkWidget* values_ = nullptr;
    GtkWidget* cbWide_ = nullptr;
    bool wide_ = false;
    PressureCurve curve_ = STRAIGHT_PRESSURE_CURVE;
    std::function<void(const PressureCurve&)> changed_;
    size_t selected_ = 1;
    bool dragging_ = false;
    std::optional<double> pressure_;  ///< Of the pen that touches the area now
};

}  // namespace zournal
