/*
 * Zournal++ (Xournal++ fork)
 *
 * Shows a pressure curve with three points that can be dragged
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>
#include <functional>

#include "gui/inputdevices/PenTablet.h"  // for PressureCurve

#include "PressureDiagram.h"

namespace zournal {

class PressureCurveEditor final: public PressureDiagram {
public:
    /// @param changed Called for each change that the user makes
    explicit PressureCurveEditor(std::function<void(const PressureCurve&)> changed);

    const PressureCurve& getCurve() const { return curve_; }
    void setCurve(const PressureCurve& curve);

private:
    double evaluate(double pressure) const override;
    void drawPoints(cairo_t* cr) const override;
    bool onPress(const GdkEventButton& event) override;
    void onDrag(const GdkEventMotion& event) override;
    void onRelease() override;
    bool onKey(guint keyval, guint state) override;
    void lowerCurve() override;

    /// Move a point as far as its neighbours allow
    void movePoint(size_t index, int pen, int line);
    void showValues();

    PressureCurve curve_ = STRAIGHT_PRESSURE_CURVE;
    std::function<void(const PressureCurve&)> changed_;
    size_t selected_ = 1;
    bool dragging_ = false;
};

}  // namespace zournal
