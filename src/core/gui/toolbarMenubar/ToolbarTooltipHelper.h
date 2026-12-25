/*
 * Zournal (Xournal++ fork)
 *
 * Formats toolbar button tooltips so every tool shows both its name and shortcut key.
 */

#pragma once

#include <string>

#include <gtk/gtk.h>

namespace zournal::tooltips {

/**
 * Look up the human-readable shortcut label for a toolbar item ID or GTK action.
 * Returns an empty string if no shortcut is assigned.
 */
std::string getShortcutForItemId(const std::string& itemId);

/**
 * Format "Base Name (Shortcut)" avoiding duplicate parenthetical suffixes.
 */
std::string formatWithShortcut(const std::string& baseName, const std::string& shortcut);

/**
 * Recursively inspect a GtkToolItem / widget tree and ensure its tooltip shows both
 * the tool name and its shortcut key (from custom single-key bindings or GtkApplication accels).
 */
void applyShortcutTooltips(GtkWidget* rootWidget, const std::string& itemId, GtkApplication* app);

/**
 * Recursively make interactive buttons inside a toolbar keyboard-focusable (used for left sidebar).
 */
void enableKeyboardFocusOnToolbarItem(GtkWidget* rootWidget);

}  // namespace zournal::tooltips
