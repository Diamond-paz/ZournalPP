/*
 * Xournal++
 *
 * Dialog for selecting a background color
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>

#include "util/Color.h"

#include "ColorPickerDialog.h"

class Settings;

/// The dialog to choose a color for a page. The colors that were chosen before are offered again.
class SelectBackgroundColorDialog: public zournal::ColorPickerDialog {
public:
    SelectBackgroundColorDialog(Settings* settings, Color current, std::function<void(Color)> callback);
};
