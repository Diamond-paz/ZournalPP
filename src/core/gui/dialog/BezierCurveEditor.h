/*
 * Zournal++ (Xournal++ fork)
 *
 * Shows a pressure curve of Bézier segments. Points and their handles can be dragged, points can be added and removed.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>
#include <functional>
#include <optional>

#include "gui/inputdevices/BezierPressureCurve.h"

#include "PressureDiagram.h"

namespace zournal {

class BezierCurveEditor final: public PressureDiagram {
public:
    /// @param changed Called for each change that the user makes
    explicit BezierCurveEditor(std::function<void(const BezierPressureCurve&)> changed);
    ~BezierCurveEditor() override;

    const BezierPressureCurve& getCurve() const { return curve_; }
    void setCurve(const BezierPressureCurve& curve);

private:
    using Part = BezierPressureCurve::Part;

    /// A point or one of its handles
    struct Item {
        size_t node = 0;
        Part part = Part::POINT;
        bool operator==(const Item&) const = default;
    };

    /// The curve is always calculated from the one at the start. So a point that came too close to another one and goes
    /// back leaves everything as it was.
    struct Drag {
        BezierPressureCurve curve;
        double x = 0;
        double y = 0;
        bool moved = false;
    };

    double evaluate(double pressure) const override;
    void drawPoints(cairo_t* cr) const override;
    bool onPress(const GdkEventButton& event) override;
    void onDrag(const GdkEventMotion& event) override;
    void onRelease() override;
    bool onKey(guint keyval, guint state) override;
    void lowerCurve() override;

    /// The closest one within the distance
    std::optional<Item> findItem(double x, double y, double distance, bool onlyPoints) const;
    void change(const BezierPressureCurve& curve);
    /// Move the selected item of the given curve
    void moveSelected(const BezierPressureCurve& from, double pen, double line, bool alone);
    void addPoint(double pen);
    /// The middle between the two points that are the furthest apart, unless there is no room for another one
    std::optional<double> getFreePlace() const;
    void removePoint(size_t node);
    void showValues();

    GtkWidget* btAdd_ = nullptr;
    GtkWidget* btRemove_ = nullptr;
    BezierPressureCurve curve_;
    std::function<void(const BezierPressureCurve&)> changed_;
    Item selected_;
    std::optional<Drag> drag_;
};

}  // namespace zournal
