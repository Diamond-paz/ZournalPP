#include "ToolbarTooltipHelper.h"

#include <unordered_map>

#include "util/raii/CStringWrapper.h"

namespace zournal::tooltips {

namespace {

std::string resolveAccelFromApp(GtkApplication* app, GtkWidget* widget) {
    if (!app || !GTK_IS_ACTIONABLE(widget)) {
        return {};
    }
    const char* actionName = gtk_actionable_get_action_name(GTK_ACTIONABLE(widget));
    if (!actionName || !*actionName) {
        return {};
    }
    GVariant* target = gtk_actionable_get_action_target_value(GTK_ACTIONABLE(widget));
    auto detailed = xoj::util::OwnedCString::assumeOwnership(g_action_print_detailed_name(actionName, target));
    if (!detailed) {
        return {};
    }

    gchar** accels = gtk_application_get_accels_for_action(app, detailed.get());
    std::string result;
    if (accels && accels[0] && *accels[0]) {
        guint key = 0;
        GdkModifierType mods = static_cast<GdkModifierType>(0);
        gtk_accelerator_parse(accels[0], &key, &mods);
        if (key != 0) {
            auto label = xoj::util::OwnedCString::assumeOwnership(gtk_accelerator_get_label(key, mods));
            if (label) {
                result = label.get();
            }
        }
    }
    g_strfreev(accels);
    return result;
}

void applyRecursive(GtkWidget* w, const std::string& fallbackShortcut, GtkApplication* app) {
    if (!w) {
        return;
    }

    if (GTK_IS_BUTTON(w) || GTK_IS_TOOL_BUTTON(w)) {
        auto currentTip = xoj::util::OwnedCString::assumeOwnership(gtk_widget_get_tooltip_text(w));
        if (currentTip && *currentTip.get()) {
            std::string shortcut = fallbackShortcut;
            if (shortcut.empty()) {
                shortcut = resolveAccelFromApp(app, w);
            }
            if (!shortcut.empty()) {
                std::string formatted = formatWithShortcut(currentTip.get(), shortcut);
                gtk_widget_set_tooltip_text(w, formatted.c_str());
            }
        }
    }

    if (GTK_IS_CONTAINER(w)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(w));
        for (GList* it = children; it != nullptr; it = it->next) {
            applyRecursive(GTK_WIDGET(it->data), fallbackShortcut, app);
        }
        g_list_free(children);
    }
}

void enableFocusRecursive(GtkWidget* w) {
    if (!w) {
        return;
    }
    if (GTK_IS_BUTTON(w)) {
        gtk_widget_set_can_focus(w, TRUE);
        gtk_style_context_add_class(gtk_widget_get_style_context(w), "zournal-sidebar-focusable");
    }
    if (GTK_IS_CONTAINER(w)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(w));
        for (GList* it = children; it != nullptr; it = it->next) {
            enableFocusRecursive(GTK_WIDGET(it->data));
        }
        g_list_free(children);
    }
}

}  // namespace

std::string getShortcutForItemId(const std::string& itemId) {
    static const std::unordered_map<std::string, std::string> kShortcuts = {
            // Core Zournal single-key & custom shortcuts
            {"PEN", "P"},
            {"ERASER", "E"},
            {"HIGHLIGHTER", "L"},
            {"HAND", "H / Hold Space"},
            {"SELECT", "S"},
            {"GRID_OVERLAY", "G"},
            {"ZOOM_FIT", "W"},
            {"FULL_VIEW", "Ctrl+Shift+F"},
            {"THEME_SWITCHER", "T"},

            // File
            {"NEW", "Ctrl+N"},
            {"OPEN", "Ctrl+O"},
            {"SAVE", "Ctrl+S"},
            {"PRINT", "Ctrl+P"},

            // Edit
            {"UNDO", "Ctrl+Z"},
            {"REDO", "Ctrl+Y"},
            {"CUT", "Ctrl+X"},
            {"COPY", "Ctrl+C"},
            {"PASTE", "Ctrl+V"},
            {"SEARCH", "Ctrl+F"},
            {"DELETE", "Del"},

            // View & Navigation
            {"PRESENTATION_MODE", "Ctrl+Shift+P"},
            {"FULLSCREEN", "F11"},
            {"SHOW_SIDEBAR", "X"},
            {"ZOOM_IN", "Ctrl++"},
            {"ZOOM_OUT", "Ctrl+-"},
            {"GOTO_FIRST", "Ctrl+Home"},
            {"GOTO_BACK", "Ctrl+PgUp"},
            {"GOTO_PAGE", "Ctrl+G"},
            {"GOTO_NEXT", "Ctrl+PgDn"},
            {"GOTO_LAST", "Ctrl+End"},
            {"GOTO_NEXT_ANNOTATED_PAGE", "Ctrl+Shift+PgDn"},
            {"GOTO_PREVIOUS_LAYER", "Shift+PgDn"},
            {"GOTO_NEXT_LAYER", "Shift+PgUp"},

            // Journal
            {"INSERT_NEW_PAGE", "Ctrl+D"},
            {"DELETE_CURRENT_PAGE", "Ctrl+Shift+Del"},

            // Tools & Shapes & Selections
            {"TEXT", ""},
            {"IMAGE", "Ctrl+Shift+I"},
            {"MATH_TEX", "Ctrl+Shift+X"},
            {"VERTICAL_SPACE", "Ctrl+Shift+V"},
            {"SELECT_RECTANGLE", "Ctrl+Shift+R"},
            {"SELECT_REGION", "Ctrl+Shift+G"},
            {"SELECT_OBJECT", "Ctrl+Shift+O"},
            {"SELECT_PDF_TEXT_LINEAR", "Ctrl+Shift+W"},
            {"SELECT_PDF_TEXT_RECT", "Ctrl+Shift+Y"},
            {"SHAPE_RECOGNIZER", "Ctrl+1"},
            {"DRAW_RECTANGLE", "Ctrl+2"},
            {"DRAW_ELLIPSE", "Ctrl+3"},
            {"DRAW_ARROW", "Ctrl+4"},
            {"DRAW_DOUBLE_ARROW", "Ctrl+5"},
            {"DRAW_COORDINATE_SYSTEM", "Ctrl+6"},
            {"RULER", "Ctrl+7"},
            {"DRAW_SPLINE", "Ctrl+8"},

            {"BRUSH_SIZE", "B"},
            {"VERY_FINE", "B"},
            {"FINE", "B"},
            {"MEDIUM", "B"},
            {"THICK", "B"},
            {"VERY_THICK", "B"},

            // The four ink colors
            {"COLOR(0)", "1"},
            {"COLOR(1)", "2"},
            {"COLOR(2)", "3"},
            {"COLOR(3)", "4"},
    };

    if (auto it = kShortcuts.find(itemId); it != kShortcuts.end()) {
        return it->second;
    }
    return {};
}

std::string formatWithShortcut(const std::string& baseName, const std::string& shortcut) {
    if (shortcut.empty()) {
        return baseName;
    }
    const std::string suffix = " (" + shortcut + ")";
    if (baseName.size() >= suffix.size() &&
        baseName.compare(baseName.size() - suffix.size(), suffix.size(), suffix) == 0) {
        return baseName;
    }
    return baseName + suffix;
}

void applyShortcutTooltips(GtkWidget* rootWidget, const std::string& itemId, GtkApplication* app) {
    const std::string shortcut = getShortcutForItemId(itemId);
    applyRecursive(rootWidget, shortcut, app);
}

void enableKeyboardFocusOnToolbarItem(GtkWidget* rootWidget) { enableFocusRecursive(rootWidget); }

}  // namespace zournal::tooltips
