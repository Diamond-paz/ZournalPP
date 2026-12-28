/*
 * Zournal++ (Xournal++ fork)
 *
 * Tells drawing tablets apart and evens out the pressure of those that need it
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <string>

#include <glib.h>  // for guint32

namespace zournal {

/**
 * How the pressure of a pen becomes line width. The default leaves it as it is.
 */
struct PenPressure {
    int evenness = 0;     ///< 0 to 100 %: how far differences in pressure are evened out
    int thickness = 100;  ///< in %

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
