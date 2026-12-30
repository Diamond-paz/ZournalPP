#include "BezierPressureCurve.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "PenTablet.h"  // for MAX_PRESSURE_CURVE_WIDTH

namespace zournal {

namespace {

CurvePosition operator+(const CurvePosition& a, const CurvePosition& b) { return {a.pen + b.pen, a.line + b.line}; }
CurvePosition operator-(const CurvePosition& a, const CurvePosition& b) { return {a.pen - b.pen, a.line - b.line}; }
CurvePosition operator*(const CurvePosition& a, double factor) { return {a.pen * factor, a.line * factor}; }

CurvePosition between(const CurvePosition& a, const CurvePosition& b, double t) { return a * (1 - t) + b * t; }

/// All points that are needed to divide a segment at t (de Casteljau)
struct Division {
    Division(const BezierNode& from, const BezierNode& to, double t):
            first(between(from.point, from.out, t)), last(between(to.in, to.point, t)) {
        const CurvePosition middle = between(from.out, to.in, t);
        in = between(first, middle, t);
        out = between(middle, last, t);
        point = between(in, out, t);
    }
    CurvePosition first;
    CurvePosition last;
    CurvePosition in;
    CurvePosition out;
    CurvePosition point;  ///< On the curve
};

/// Where on a segment the pressure has this value. It rises from one end to the other, so there is one place.
/// Takes less than a microsecond.
double findPressure(const BezierNode& from, const BezierNode& to, double pen) {
    if (pen <= from.point.pen || pen >= to.point.pen) {
        return pen <= from.point.pen ? 0 : 1;
    }
    double low = 0;
    double high = 1;
    for (int i = 0; i < 40; ++i) {
        const double middle = (low + high) / 2;
        (Division(from, to, middle).point.pen < pen ? low : high) = middle;
    }
    return (low + high) / 2;
}

std::vector<BezierNode> straightLine() {
    return {{{0, 0}, {0, 0}, {100.0 / 3, 100.0 / 3}}, {{100, 100}, {200.0 / 3, 200.0 / 3}, {100, 100}}};
}

std::vector<BezierNode> clean(std::vector<BezierNode> nodes, double maxLine) {
    auto possible = [](const CurvePosition& p) { return std::isfinite(p.pen) && std::isfinite(p.line); };
    if (nodes.size() < 2 || !std::all_of(nodes.begin(), nodes.end(), [&](const auto& n) {
            return possible(n.point) && possible(n.in) && possible(n.out);
        })) {
        return straightLine();
    }
    nodes.resize(std::min(nodes.size(), BezierPressureCurve::MAX_POINTS));

    constexpr double STEP = BezierPressureCurve::MIN_STEP;
    constexpr double HANDLE = BezierPressureCurve::MIN_HANDLE;
    const size_t last = nodes.size() - 1;
    for (size_t i = 0; i <= last; ++i) {
        auto& point = nodes[i].point;
        point.pen = i == 0    ? 0 :
                    i == last ? 100 :
                                std::clamp(point.pen, nodes[i - 1].point.pen + STEP,
                                           100 - STEP * static_cast<double>(last - i));
        point.line = std::clamp(point.line, 0.0, maxLine);
    }
    for (size_t i = 0; i <= last; ++i) {
        auto& [point, in, out] = nodes[i];
        in = i == 0 ? point :
                      CurvePosition{std::clamp(in.pen, nodes[i - 1].point.pen, point.pen - HANDLE),
                                    std::clamp(in.line, 0.0, maxLine)};
        out = i == last ? point :
                          CurvePosition{std::clamp(out.pen, point.pen + HANDLE, nodes[i + 1].point.pen),
                                        std::clamp(out.line, 0.0, maxLine)};
    }
    return nodes;
}

/**
 * Give a handle a new direction and length. If there is not enough room for it, it gets shorter instead of changing its
 * direction, as long as it does not get too short.
 */
void setHandle(std::vector<BezierNode>& nodes, size_t node, BezierPressureCurve::Part part, CurvePosition offset,
               double maxLine) {
    const CurvePosition& point = nodes[node].point;
    const bool in = part == BezierPressureCurve::Part::HANDLE_IN;
    const double width = std::abs(nodes[in ? node - 1 : node + 1].point.pen - point.pen);
    const double height = offset.line > 0 ? maxLine - point.line : point.line;
    double factor = 1;
    if (std::abs(offset.pen) > width) {
        factor = width / std::abs(offset.pen);
    }
    if (std::abs(offset.line) > height) {
        factor = std::min(factor, height / std::abs(offset.line));
    }
    if (std::abs(offset.pen) * factor >= BezierPressureCurve::MIN_HANDLE) {
        offset = offset * factor;
    }
    (in ? nodes[node].in : nodes[node].out) = point + offset;
}

}  // namespace

BezierPressureCurve::BezierPressureCurve(): nodes(straightLine()) {}

BezierPressureCurve::BezierPressureCurve(std::vector<BezierNode> nodes):
        nodes(clean(std::move(nodes), MAX_PRESSURE_CURVE_WIDTH)) {}

bool BezierPressureCurve::has(size_t node, Part part) const {
    return node < nodes.size() && !(part == Part::HANDLE_IN && node == 0) &&
           !(part == Part::HANDLE_OUT && node + 1 == nodes.size());
}

const CurvePosition& BezierPressureCurve::get(size_t node, Part part) const {
    const auto& n = nodes[node];
    return part == Part::POINT ? n.point : part == Part::HANDLE_IN ? n.in : n.out;
}

size_t BezierPressureCurve::findSegment(double pen) const {
    size_t i = 0;
    while (i + 2 < nodes.size() && pen >= nodes[i + 1].point.pen) {
        ++i;
    }
    return i;
}

double BezierPressureCurve::evaluate(double pressure) const {
    const double pen = std::clamp(pressure, 0.0, 1.0) * 100;
    const size_t i = findSegment(pen);
    return Division(nodes[i], nodes[i + 1], findPressure(nodes[i], nodes[i + 1], pen)).point.line / 100;
}

BezierPressureCurve BezierPressureCurve::withPointAt(size_t node, CurvePosition to, double maxLine) const {
    auto result = nodes;
    auto& point = result[node].point;
    if (node > 0 && node + 1 < nodes.size()) {
        point.pen = std::clamp(to.pen, nodes[node - 1].point.pen + MIN_STEP, nodes[node + 1].point.pen - MIN_STEP);
    }
    point.line = std::clamp(to.line, 0.0, maxLine);

    // The four handles of the segments before and after the point
    auto follow = [&](size_t n, Part part) {
        const size_t other = part == Part::HANDLE_IN ? n - 1 : n + 1;
        const double factor = (result[other].point.pen - result[n].point.pen) /
                              (nodes[other].point.pen - nodes[n].point.pen);
        setHandle(result, n, part, (get(n, part) - nodes[n].point) * factor, maxLine);
    };
    if (node > 0) {
        follow(node - 1, Part::HANDLE_OUT);
        follow(node, Part::HANDLE_IN);
    }
    if (node + 1 < nodes.size()) {
        follow(node, Part::HANDLE_OUT);
        follow(node + 1, Part::HANDLE_IN);
    }
    return BezierPressureCurve(clean(std::move(result), maxLine));
}

BezierPressureCurve BezierPressureCurve::withHandleAt(size_t node, Part handle, CurvePosition to, bool alone,
                                                      double maxLine) const {
    auto result = nodes;
    (handle == Part::HANDLE_IN ? result[node].in : result[node].out) = to;
    result = clean(std::move(result), maxLine);

    const Part other = handle == Part::HANDLE_IN ? Part::HANDLE_OUT : Part::HANDLE_IN;
    if (!alone && has(node, other)) {
        const auto& [point, in, out] = result[node];
        const CurvePosition offset = (handle == Part::HANDLE_IN ? in : out) - point;
        const CurvePosition before = get(node, other) - point;
        const double length = std::hypot(before.pen, before.line) / std::hypot(offset.pen, offset.line);
        setHandle(result, node, other, offset * -length, maxLine);
    }
    return BezierPressureCurve(clean(std::move(result), maxLine));
}

std::optional<BezierPressureCurve> BezierPressureCurve::withNewPoint(double pen, double maxLine) const {
    const size_t i = findSegment(pen);
    const double min = nodes[i].point.pen + MIN_STEP;
    const double max = nodes[i + 1].point.pen - MIN_STEP;
    if (nodes.size() == MAX_POINTS || min > max) {
        return std::nullopt;
    }
    pen = std::clamp(pen, min, max);

    const Division division(nodes[i], nodes[i + 1], findPressure(nodes[i], nodes[i + 1], pen));
    const CurvePosition point{pen, division.point.line};
    auto result = nodes;
    result.insert(result.begin() + static_cast<std::ptrdiff_t>(i) + 1, BezierNode{point, point, point});
    setHandle(result, i, Part::HANDLE_OUT, division.first - nodes[i].point, maxLine);
    setHandle(result, i + 1, Part::HANDLE_IN, division.in - point, maxLine);
    setHandle(result, i + 1, Part::HANDLE_OUT, division.out - point, maxLine);
    setHandle(result, i + 2, Part::HANDLE_IN, division.last - nodes[i + 1].point, maxLine);
    return BezierPressureCurve(clean(std::move(result), maxLine));
}

BezierPressureCurve BezierPressureCurve::withoutPoint(size_t node, double maxLine) const {
    if (!has(node, Part::HANDLE_IN) || !has(node, Part::HANDLE_OUT)) {
        return *this;
    }
    // The opposite of a division: a point that was only added disappears without a trace
    const auto& [point, in, out] = nodes[node];
    const double t = (point.pen - in.pen) / (out.pen - in.pen);
    const CurvePosition first = (nodes[node - 1].out - nodes[node - 1].point) * (1 / t);
    const CurvePosition last = (nodes[node + 1].in - nodes[node + 1].point) * (1 / (1 - t));
    auto result = nodes;
    result.erase(result.begin() + static_cast<std::ptrdiff_t>(node));
    setHandle(result, node - 1, Part::HANDLE_OUT, first, maxLine);
    setHandle(result, node, Part::HANDLE_IN, last, maxLine);
    return BezierPressureCurve(clean(std::move(result), maxLine));
}

BezierPressureCurve BezierPressureCurve::withMaxLine(double maxLine) const {
    return BezierPressureCurve(clean(nodes, maxLine));
}

}  // namespace zournal
