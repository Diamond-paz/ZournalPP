/*
 * Zournal++ (Xournal++ fork)
 *
 * Tells drawing tablets apart and evens out the pressure of those that need it
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <array>
#include <span>
#include <string>

#include <glib.h>  // for guint32

#include "BezierPressureCurve.h"

namespace zournal {

/// A pressure of the pen, and the line width it gives in relation to the brush. Both in %
struct PressurePoint {
    int pen = 0;
    int line = 0;
    bool operator==(const PressurePoint&) const = default;
};

/// From the lightest to the strongest pressure. The first point belongs to 0 %, the last one to 100 %.
using PressureCurve = std::array<PressurePoint, 3>;
constexpr PressureCurve STRAIGHT_PRESSURE_CURVE = {{{0, 0}, {50, 50}, {100, 100}}};
/// The line width that is the size of the brush. This is as wide as a line gets without a curve, at full pressure.
constexpr int BRUSH_PRESSURE_CURVE_WIDTH = 100;
/// A curve may go beyond the size of the brush: the pressure is a factor for the line width, and it may be above 1
constexpr int MAX_PRESSURE_CURVE_WIDTH = 150;
constexpr int MIN_PRESSURE_CURVE_STEP = 2;  ///< Between two points

/// A smooth curve through all points that does not go beyond them. Pressure and result are 1 for 100 %.
double evaluatePressureCurve(const PressureCurve& curve, double pressure);
/// Bring points into order and into their limits, e.g. those of a file that was edited
PressureCurve cleanPressureCurve(PressureCurve curve);
/// The curve that comes closest to one with more points. Earlier versions had five.
PressureCurve simplifyPressureCurve(std::span<const PressurePoint> points);

/**
 * How the pressure of a pen becomes line width. The default leaves it as it is.
 */
struct PenPressure {
    /// Only the values of one mode are applied. Those of the others are kept for the next time they are chosen.
    enum class Mode { SIMPLE, CURVE, BEZIER };

    Mode mode = Mode::SIMPLE;
    int evenness = 0;     ///< Simple: 0 to 100 %, how far differences in pressure are evened out
    int thickness = 100;  ///< Simple: in %
    PressureCurve curve = STRAIGHT_PRESSURE_CURVE;
    BezierPressureCurve bezier;

    double apply(double pressure) const;
    bool operator==(const PenPressure&) const = default;
};

struct PenTablet {
    std::string id;     ///< The same in every session. Used to store the settings of this tablet
    std::string label;  ///< For the user
    PenPressure defaultPressure;
};

/**
 * @param devicePath name of the device in Windows, e.g. \\?\HID#VID_256C&PID_006D&MI_01&Col01#...
 * @param maxPressure largest pressure value that the device can report, 0 if unknown
 */
PenTablet identifyPenTablet(const std::string& devicePath, long maxPressure);

/**
 * GDK gives the pens of two tablets the same name, for example because a driver passes both on. Windows knows which device
 * a message comes from, therefore this is noted before GDK turns the message into an event.
 */
namespace win32 {
/// To be called for each pointer message, before GDK gets it
void recordPenTablet(void* sourceDevice, guint32 time);
/// Devices were connected or removed
void forgetPenDevices();
/// The tablet an event of the given time comes from, or nullptr if this is not known
const PenTablet* getPenTabletAt(guint32 time);
/// The tablet whose pen was seen last, or nullptr
const PenTablet* getLastPenTablet();
}  // namespace win32

}  // namespace zournal
