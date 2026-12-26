/*
 * Zournal++ (Xournal++ fork)
 *
 * Forces pure-black Windows DWM title bars on the main window and all GTK dialogs,
 * plus Win32 canvas context-menu / system-menu suppression for Stylus Button 2.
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
 * receives a pure-black title bar matching the dark toolbar theme.
 */
void installGlobalDarkTitlebarHook();

/**
 * Restore and reliably bring a GTK top-level window to the foreground on Windows.
 */
void bringWindowToForeground(GtkWidget* window);
void allowAnyProcessSetForeground();

/**
 * Subclass the main window HWND on Windows to block WM_CONTEXTMENU, stray
 * WM_NCRBUTTONDOWN/UP, and DefWindowProc SC_KEYMENU/SC_MOUSEMENU system menus
 * triggered over the canvas or immediately after a stylus right-button press,
 * while preserving normal right-click behavior on menus, tab bar, and sidebars.
 */
void installCanvasContextMenuGuard(GtkWidget* mainWindow, GtkWidget* canvasWidget);

/**
 * Record a timestamp whenever Stylus Button 2 (button 3) is pressed/released so
 * delayed Win32 WM_CONTEXTMENU / WM_SYSCOMMAND follow-up messages are suppressed.
 */
void recordStylusRightButtonActivity();

}  // namespace zournal::win32
