/*
 * Zournal (Xournal++ fork)
 *
 * Forces pure-black Windows DWM title bars on the main window and all GTK dialogs.
 */

#pragma once

#include <gtk/gtk.h>

namespace zournal::win32 {

/**
 * Apply pure-black Win32 DWM title bar styling to a realized GtkWindow / GtkDialog.
 */
void applyDarkTitlebar(GtkWidget* window);

/**
 * Install global GTK_TYPE_WINDOW realize/map emission hooks so every window and dialog
 * (Preferences, Insert LaTeX, Select Background Color, File Choosers, Message Boxes, etc.)
 * receives a pure-black title bar matching the dark toolbar theme.
 */
void installGlobalDarkTitlebarHook();

}  // namespace zournal::win32
