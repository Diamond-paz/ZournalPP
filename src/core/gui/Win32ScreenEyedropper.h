/*
 * Zournal++ (Xournal++ fork)
 *
 * Screen-wide multi-monitor eyedropper color picker injected automatically into
 * every GtkColorChooserDialog across the entire application.
 */

#pragma once

#include <gtk/gtk.h>

namespace zournal::win32 {

/**
 * Install a global GTK_TYPE_COLOR_CHOOSER_DIALOG realize hook so every color selection
 * dialog (Pen/Highlighter Select Color, Select Background Color, Page Template, Preferences)
 * gains a screen-wide multi-monitor Eyedropper button.
 */
void installGlobalScreenEyedropperHook();

}  // namespace zournal::win32
