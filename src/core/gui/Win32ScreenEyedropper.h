/*
 * Zournal++ (Xournal++ fork)
 *
 * Pick a color from anywhere on any monitor
 */

#pragma once

#include <optional>

#include "util/Color.h"

namespace zournal::win32 {

/// Whether there is an eyedropper on this system
bool hasScreenEyedropper();

/// Waits until a pixel is clicked. Nothing is returned if it is canceled with Esc or a right-click.
std::optional<Color> pickColorFromScreen();

}  // namespace zournal::win32
