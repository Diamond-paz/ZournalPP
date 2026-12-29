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
 * triggered over the canvas, immediately after a stylus right-button press, or by
 * the pen on the title bar and window frame, while preserving normal right-click
 * behavior on menus, tab bar, and sidebars, and of a mouse on the title bar.
 * Every window made afterwards with a system menu gets the same guard for its frame.
 */
void installCanvasContextMenuGuard(GtkWidget* mainWindow, GtkWidget* canvasWidget);

/**
 * Record a timestamp whenever Stylus Button 2 (button 3) is pressed/released so
 * delayed Win32 WM_CONTEXTMENU / WM_SYSCOMMAND follow-up messages are suppressed.
 */
void recordStylusRightButtonActivity();

/**
 * Record that the pen is in use. A right click on a title bar comes from its button then and does not open the system
 * menu, because drivers report that button as the right button of an ordinary mouse.
 */
void recordPenActivity();

/**
 * @return whether the event that is being processed comes from a pen, although its driver may report a mouse
 */
bool isPenInUse();

/**
 * @return whether the right mouse button is down as of the message being processed
 */
bool isRightMouseButtonDown();

}  // namespace zournal::win32
