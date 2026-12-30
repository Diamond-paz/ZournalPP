/*
 * Zournal++ (Xournal++ fork)
 *
 * A color as hue, saturation and value, the way people pick one
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <optional>
#include <string>
#include <string_view>

#include "util/Color.h"

namespace zournal {

struct HsvColor {
    double hue = 0;         ///< In degrees, 0 to 360. Both ends are red
    double saturation = 0;  ///< 0 to 1
    double value = 0;       ///< 0 to 1

    /**
     * @param before Gray has no hue, and black has no saturation either. They are taken from here, so that a color does not
     *               lose them on its way through gray or black.
     */
    static HsvColor from(Color color, const HsvColor& before);
    static HsvColor from(Color color) { return from(color, HsvColor{}); }
    /// Without transparency
    Color toColor() const;
};

/// "#RRGGBB"
std::string toHexString(Color color);
/// RRGGBB or RGB, with or without # and with spaces around it
std::optional<Color> parseHexString(std::string_view text);

}  // namespace zournal
