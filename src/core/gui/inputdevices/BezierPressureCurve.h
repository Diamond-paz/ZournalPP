/*
 * Zournal++ (Xournal++ fork)
 *
 * A pressure curve made of cubic Bézier segments
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>
#include <optional>
#include <vector>

namespace zournal {

/// A pressure of the pen, and a line width in relation to the brush. Both in %
struct CurvePosition {
    double pen = 0;
    double line = 0;
    bool operator==(const CurvePosition&) const = default;
};

/// A point of the curve, which comes from the direction of one handle and leaves in the direction of the other one
struct BezierNode {
    CurvePosition point;
    CurvePosition in;   ///< On the side of the point before. The first point has none: it is the point itself
    CurvePosition out;  ///< On the side of the next point. The last point has none
    bool operator==(const BezierNode&) const = default;
};

/**
 * The first point belongs to a pressure of 0 %, the last one to 100 %.
 *
 * A handle stays between its point and the next one on its side. So the pressure only ever rises along the curve, and
 * each pressure has exactly one line width.
 */
class BezierPressureCurve {
public:
    enum class Part { POINT, HANDLE_IN, HANDLE_OUT };

    static constexpr size_t MAX_POINTS = 10;
    static constexpr double MIN_STEP = 4;    ///< Pressure between two points
    static constexpr double MIN_HANDLE = 3;  ///< From a point to its handle. Closer, the point would hide it

    /// The straight line. It changes nothing.
    BezierPressureCurve();
    /// Values that are not possible are put right, e.g. those of a file that was edited
    explicit BezierPressureCurve(std::vector<BezierNode> nodes);

    const std::vector<BezierNode>& getNodes() const { return nodes; }
    bool has(size_t node, Part part) const;
    const CurvePosition& get(size_t node, Part part) const;

    /// Pressure and result are 1 for 100 %
    double evaluate(double pressure) const;

    /**
     * The curve after a change. No part of it gets wider than maxLine.
     *
     * A point stops before its neighbours. The handles next to it keep their direction, and their part of the way.
     */
    BezierPressureCurve withPointAt(size_t node, CurvePosition to, double maxLine) const;
    /// @param alone If not set, the other handle of the point turns as well, so that the curve has no corner there
    BezierPressureCurve withHandleAt(size_t node, Part handle, CurvePosition to, bool alone, double maxLine) const;
    /// With one more point, or nothing if there is no room for it. The curve keeps its shape.
    std::optional<BezierPressureCurve> withNewPoint(double pen, double maxLine) const;
    /// The first and the last point cannot be removed
    BezierPressureCurve withoutPoint(size_t node, double maxLine) const;
    BezierPressureCurve withMaxLine(double maxLine) const;

    bool operator==(const BezierPressureCurve&) const = default;

private:
    /// The point where the segment with this pressure starts
    size_t findSegment(double pen) const;

    std::vector<BezierNode> nodes;
};

}  // namespace zournal
