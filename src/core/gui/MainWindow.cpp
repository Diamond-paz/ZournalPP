#include "MainWindow.h"

#include <regex>
#include <utility>  // for exchange

#include <gdk-pixbuf/gdk-pixbuf.h>  // for gdk_pixbuf_new_fr...
#include <gdk/gdk.h>                // for gdk_screen_get_de...
#include <gio/gio.h>                // for g_cancellable_is_...
#include <gtk/gtkcssprovider.h>     // for gtk_css_provider_...

#include "control/AudioController.h"                    // for AudioController
#include "control/Control.h"                            // for Control
#include "control/DeviceListHelper.h"                   // for getSourceMapping
#include "control/ScrollHandler.h"                      // for ScrollHandler
#include "control/StylusHotkeyManager.h"                // for StylusHotkeyManager
#include "control/TabManager.h"                         // for TabManager
#include "control/actions/ActionDatabase.h"             // for ActionDatabase
#include "control/jobs/XournalScheduler.h"              // for XournalScheduler
#include "control/layer/LayerController.h"              // for LayerController
#include "control/settings/Settings.h"                  // for Settings
#include "control/settings/SettingsEnums.h"             // for SCROLLBAR_HIDE_HO...
#include "control/themes/PdfThemeRegistry.h"            // for PdfThemeDefinition
#include "control/zoom/ZoomControl.h"                   // for ZoomControl
#include "gui/FloatingToolbox.h"                        // for FloatingToolbox
#include "gui/GladeGui.h"                               // for GladeGui
#include "gui/PdfFloatingToolbox.h"                     // for PdfFloatingToolbox
#include "gui/SearchBar.h"                              // for SearchBar
#include "gui/inputdevices/DialControl.h"               // for installDial
#include "gui/inputdevices/InputContext.h"              // for InputContext
#include "gui/inputdevices/InputEvents.h"               // for INPUT_DEVICE_TOUC...
#include "gui/menus/menubar/Menubar.h"                  // for Menubar
#include "gui/menus/menubar/ToolbarSelectionSubmenu.h"  // for ToolbarSelectionSubmenu
#include "gui/scroll/ScrollHandling.h"                  // for ScrollHandling
#include "gui/sidebar/Sidebar.h"                        // for Sidebar
#include "gui/toolbarMenubar/ToolMenuHandler.h"         // for ToolMenuHandler
#include "gui/toolbarMenubar/model/ToolbarData.h"       // for ToolbarData
#include "gui/toolbarMenubar/model/ToolbarModel.h"      // for ToolbarModel
#include "gui/widgets/SpinPageAdapter.h"                // for SpinPageAdapter
#include "gui/widgets/XournalWidget.h"                  // for gtk_xournal_get_l...
#include "util/GListView.h"                             // for GListView, GListV...
#include "util/GtkUtil.h"                               // for getWidgetDPI
#include "util/PathUtil.h"                              // for getConfigFile
#include "util/StringUtils.h"                           // for char_cast
#include "util/Util.h"                                  // for execInUiThread, npos
#include "util/XojMsgBox.h"                             // for XojMsgBox
#include "util/glib_casts.h"                            // for wrap_for_once_v
#include "util/gtk4_helper.h"                           // for gtk_widget_get_width
#include "util/i18n.h"                                  // for FS, _F
#include "util/raii/CStringWrapper.h"                   // for OwnedCString

#include "GladeSearchpath.h"     // for GladeSearchpath
#include "TabBar.h"              // for TabBar
#include "ToolbarDefinitions.h"  // for TOOLBAR_DEFINITIO...
#include "Win32DarkTitlebar.h"   // for applyDarkTitlebar
#include "XournalView.h"         // for XournalView
#include "config-dev.h"          // for TOOLBAR_CONFIG
#include "filesystem.h"          // for path, exists

#ifdef __APPLE__
// the following header file contains a definition of struct Point that conflicts with model/Point.h
#define Point Point_CF
#include <CoreFoundation/CoreFoundation.h>
#undef Point
#endif

using std::string;


static void themeCallback(GObject*, GParamSpec*, gpointer data) { static_cast<MainWindow*>(data)->updateColorscheme(); }

/// Keys without modifier that select or change a tool
static bool isToolKey(guint keyval) {
    static constexpr std::string_view KEYS = "pelhsgwztcbx1234";
    const guint c = gdk_keyval_to_unicode(gdk_keyval_to_lower(keyval));
    return c != 0 && c < 0x80 && KEYS.find(static_cast<char>(c)) != std::string_view::npos;
}

/**
 * GTK shows and widens the scrollbars as soon as a pen moves anywhere above the page. That is useful to find the way around,
 * but in the way of whoever writes.
 */
static gboolean scrollbarsForPointer(GtkWidget* scrolledWindow, GdkEvent* event) {
    using Handler = gboolean (*)(GtkWidget*, GdkEvent*);
    auto* const object = G_OBJECT(scrolledWindow);
    const auto original = reinterpret_cast<Handler>(g_object_get_data(object, "zournal-scrollbar-handler"));
    const auto* view = static_cast<const XournalView*>(g_object_get_data(object, "zournal-view"));

    if (event->type == GDK_MOTION_NOTIFY) {
        GdkDevice* device = gdk_event_get_source_device(event);
        const auto source = device ? gdk_device_get_source(device) : GDK_SOURCE_MOUSE;
        const bool pen = source == GDK_SOURCE_PEN || source == GDK_SOURCE_ERASER ||
                         (source == GDK_SOURCE_MOUSE && zournal::win32::isPenInUse());
        if (pen && !view->isNavigating() && !GTK_IS_SCROLLBAR(gtk_get_event_widget(event))) {
            if (g_object_get_data(object, "zournal-scrollbars-wide")) {
                // They have been needed until now. GTK makes them narrow again while something is dragged.
                g_object_set_data(object, "zournal-scrollbars-wide", nullptr);
                GdkEvent* drag = gdk_event_copy(event);
                drag->motion.state |= GDK_BUTTON1_MASK;
                original(scrolledWindow, drag);
                gdk_event_free(drag);
            }
            return GDK_EVENT_PROPAGATE;
        }
        g_object_set_data(object, "zournal-scrollbars-wide", GINT_TO_POINTER(1));
    }
    return original(scrolledWindow, event);
}

static void keepScrollbarsFromPen(GtkWidget* scrolledWindow, XournalView* view) {
    constexpr const char* GTK_HANDLER = "captured-event-handler";
    auto* const object = G_OBJECT(scrolledWindow);
    if (gpointer original = g_object_get_data(object, GTK_HANDLER)) {
        g_object_set_data(object, "zournal-scrollbar-handler", original);
        g_object_set_data(object, "zournal-view", view);
        g_object_set_data(object, GTK_HANDLER, reinterpret_cast<gpointer>(&scrollbarsForPointer));
    }
}

/// Applies the look of the active window without a transition, see xournalpp.css
static void skipFadeToFront(GtkWidget* window) {
    static constexpr const char* CSS_CLASS = "coming-to-front";
    GtkStyleContext* context = gtk_widget_get_style_context(window);
    if (gtk_style_context_has_class(context, CSS_CLASS)) {
        return;
    }
    gtk_style_context_add_class(context, CSS_CLASS);
    // The new styles are found between the first and the second call
    auto removeClass = +[](GtkWidget* window, GdkFrameClock*, gpointer data) -> gboolean {
        if (std::exchange(*static_cast<bool*>(data), false)) {
            return G_SOURCE_CONTINUE;
        }
        gtk_style_context_remove_class(gtk_widget_get_style_context(window), CSS_CLASS);
        return G_SOURCE_REMOVE;
    };
    gtk_widget_add_tick_callback(window, removeClass, new bool(true),
                                 +[](gpointer isFirstCall) { delete static_cast<bool*>(isFirstCall); });
}

MainWindow::MainWindow(GladeSearchpath* gladeSearchPath, Control* control, GtkApplication* parent):
        GladeGui(gladeSearchPath, "main.glade", "mainWindow"),
        control(control),
        toolbar(std::make_unique<ToolMenuHandler>(control, this)),
        menubar(std::make_unique<Menubar>()) {
    gtk_window_set_application(GTK_WINDOW(getWindow()), parent);

    panedContainerWidget.reset(get("panelMainContents"), xoj::util::ref);
    boxContainerWidget.reset(get("mainContentContainer"), xoj::util::ref);
    mainContentWidget.reset(get("boxContents"), xoj::util::ref);
    sidebarWidget.reset(get("sidebar"), xoj::util::ref);

    loadMainCSS(gladeSearchPath, "xournalpp.css");

    GtkOverlay* overlay = GTK_OVERLAY(get("mainOverlay"));
    this->pdfFloatingToolBox = std::make_unique<PdfFloatingToolbox>(this, overlay);
    this->floatingToolbox = std::make_unique<FloatingToolbox>(this, overlay);

    for (size_t i = 0; i < TOOLBAR_DEFINITIONS_LEN; i++) {
        this->toolbarWidgets[i].reset(get(TOOLBAR_DEFINITIONS[i].guiName), xoj::util::ref);
    }

    initXournalWidget();

    setSidebarVisible(control->getSettings()->isSidebarVisible());

    // Window handler
    g_signal_connect(this->window, "delete-event", xoj::util::wrap_for_g_callback_v<deleteEventCallback>,
                     this->control);
#if GTK_MAJOR_VERSION == 3
    g_signal_connect(this->window, "notify::is-maximized", xoj::util::wrap_for_g_callback_v<windowMaximizedCallback>,
                     this);
#else
    g_signal_connect(this->window, "notify::maximized", xoj::util::wrap_for_g_callback_v<windowMaximizedCallback>,
                     this);
#endif

    // "watch over" all key events (Zournal tab shortcuts + left-sidebar keyboard return-to-canvas)
    auto keyPressHandler = +[](GtkWidget* w, GdkEvent* e, gpointer data) -> gboolean {
        auto* self = static_cast<MainWindow*>(data);
        auto* ke = reinterpret_cast<GdkEventKey*>(e);
        const auto mods = ke->state & gtk_accelerator_get_default_mod_mask();
        const guint kv = ke->keyval;

        if (self && self->control && mods == 0 && kv == GDK_KEY_F5) {
            self->control->reloadCurrentFile();
            return TRUE;
        }

        if (self && self->control && self->control->getTabManager()) {
            auto* tm = self->control->getTabManager();
            if (mods == GDK_CONTROL_MASK && (kv == GDK_KEY_Tab || kv == GDK_KEY_KP_Tab)) {
                tm->nextTab();
                return TRUE;
            }
            if (mods == (GDK_CONTROL_MASK | GDK_SHIFT_MASK) &&
                (kv == GDK_KEY_ISO_Left_Tab || kv == GDK_KEY_Tab || kv == GDK_KEY_KP_Tab)) {
                tm->prevTab();
                return TRUE;
            }
            if (mods == GDK_CONTROL_MASK && (kv == GDK_KEY_t || kv == GDK_KEY_T)) {
                tm->newBlankTab();
                return TRUE;
            }
            if (mods == (GDK_CONTROL_MASK | GDK_SHIFT_MASK) && (kv == GDK_KEY_t || kv == GDK_KEY_T)) {
                tm->reopenLastClosedTab();
                return TRUE;
            }
            if (mods == GDK_CONTROL_MASK && (kv == GDK_KEY_w || kv == GDK_KEY_W)) {
                tm->closeTab(tm->activeIndex());
                return TRUE;
            }
        }

        if (self && self->isLeftToolbarFocused() && !self->isTextFieldFocused()) {
            if (kv == GDK_KEY_Escape) {
                self->xournal->requestFocus();
                return TRUE;
            }
            if (kv == GDK_KEY_Return || kv == GDK_KEY_KP_Enter) {
                if (GtkWidget* focused = gtk_window_get_focus(GTK_WINDOW(w))) {
                    gtk_widget_activate(focused);
                }
                self->xournal->requestFocus();
                return TRUE;
            }
            if (mods == 0 && (isToolKey(kv) || kv == GDK_KEY_space || kv == GDK_KEY_BackSpace)) {
                KeyEvent wrapped{kv, static_cast<GdkModifierType>(0), e};
                if (self->xournal->onKeyPressEvent(wrapped)) {
                    return TRUE;
                }
            }
        }

        if (gtk_window_propagate_key_event(GTK_WINDOW(w), ke)) {
            return TRUE;
        }
        return self && mods == 0 && self->handleUnusedKey(kv, e);
    };
    auto keyReleaseHandler = +[](GtkWidget* w, GdkEvent* e, gpointer data) -> gboolean {
        auto* self = static_cast<MainWindow*>(data);
        auto* ke = reinterpret_cast<GdkEventKey*>(e);
        const guint kv = ke->keyval;
        if (self && self->xournal &&
            (kv == GDK_KEY_space || kv == GDK_KEY_e || kv == GDK_KEY_E || kv == GDK_KEY_z || kv == GDK_KEY_Z ||
             kv == GDK_KEY_s || kv == GDK_KEY_S)) {
            KeyEvent wrapped{kv, static_cast<GdkModifierType>(ke->state & gtk_accelerator_get_default_mod_mask()), e};
            if (self->xournal->onKeyReleaseEvent(wrapped)) {
                return TRUE;
            }
        }
        return gtk_window_propagate_key_event(GTK_WINDOW(w), ke);
    };
    g_signal_connect(this->window, "key-press-event", G_CALLBACK(keyPressHandler), this);
    g_signal_connect(this->window, "key-release-event", G_CALLBACK(keyReleaseHandler), this);
    g_signal_connect(this->window, "state-flags-changed",
                     G_CALLBACK(+[](GtkWidget* window, GtkStateFlags before, gpointer) {
                         if (before & ~gtk_widget_get_state_flags(window) & GTK_STATE_FLAG_BACKDROP) {
                             skipFadeToFront(window);
                         }
                     }),
                     nullptr);
    g_signal_connect(this->window, "focus-in-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventFocus*, gpointer data) -> gboolean {
                         auto* self = static_cast<MainWindow*>(data);
                         if (self && self->control && self->control->getTabManager()) {
                             self->control->getTabManager()->onWindowFocused();
                         }
                         return FALSE;
                     }),
                     this);
    g_signal_connect(this->window, "focus-out-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventFocus*, gpointer data) -> gboolean {
                         auto* self = static_cast<MainWindow*>(data);
                         if (self && self->control) {
                             if (auto* win = self->control->getWindow(); win && win->getXournal()) {
                                 GtkWidget* xw = win->getXournal()->getWidget();
                                 if (xw && GTK_IS_XOURNAL(xw) && GTK_XOURNAL(xw)->input) {
                                     GTK_XOURNAL(xw)->input->resetAllTransientInputStates();
                                 } else {
                                     win->getXournal()->resetTransientToolStates();
                                 }
                             } else if (auto* shm = self->control->getStylusHotkeyManager()) {
                                 shm->cancelAllHolds();
                             }
                         }
                         return FALSE;
                     }),
                     this);

    updateScrollbarSidebarPosition();

    gtk_window_set_default_size(GTK_WINDOW(this->window), control->getSettings()->getMainWndWidth(),
                                control->getSettings()->getMainWndHeight());

    if (control->getSettings()->isMainWndMaximized()) {
        gtk_window_maximize(GTK_WINDOW(this->window));
    } else {
        gtk_window_unmaximize(GTK_WINDOW(this->window));
    }

    Util::execInUiThread([=]() {
        // Execute after the window is visible, else the check won't work
        control->setShowMenubar(control->getSettings()->isMenubarVisible());
    });

    // Drag and Drop
    g_signal_connect(this->window, "drag-data-received", G_CALLBACK(dragDataRecived), this);

    gtk_drag_dest_set(this->window, GTK_DEST_DEFAULT_ALL, nullptr, 0, GDK_ACTION_COPY);
    gtk_drag_dest_add_uri_targets(this->window);
    gtk_drag_dest_add_image_targets(this->window);
    gtk_drag_dest_add_text_targets(this->window);

    g_signal_connect(gtk_widget_get_settings(this->window), "notify::gtk-theme-name", G_CALLBACK(themeCallback), this);
    g_signal_connect(gtk_widget_get_settings(this->window), "notify::gtk-application-prefer-dark-theme",
                     G_CALLBACK(themeCallback), this);

    updateColorscheme();
}

void MainWindow::populate(GladeSearchpath* gladeSearchPath) {

    toolbar->populate(gladeSearchPath);
    menubar->populate(gladeSearchPath, this);

    // Mount Zournal multi-file tab strip right above mainContainerBox (below top toolbars)
    this->tabBar = std::make_unique<zournal::TabBar>();
    if (GtkWidget* mainBox = get("mainBox")) {
        gtk_box_pack_start(GTK_BOX(mainBox), this->tabBar->getWidget(), FALSE, TRUE, 0);
        gtk_box_reorder_child(GTK_BOX(mainBox), this->tabBar->getWidget(), 2);
    }
    if (auto* tm = this->control->getTabManager()) {
        tm->attachTabBar(this->tabBar.get());
        tm->ensureInitialTab();
    }

    // need to create tool buttons registered in plugins, so they can be added to toolbars
    control->registerPluginToolButtons(this->toolbar.get());

    createToolbar();
    updateThemeStyling(zournal::themes::PdfThemeRegistry::findById(control->getActivePdfThemeId()));

    setToolbarVisible(control->getSettings()->isToolbarVisible());
}

GMenuModel* MainWindow::getMenuModel() const { return menubar->getModel(); }

MainWindow::~MainWindow() = default;

struct ThemeProperties {
    bool dark;
    bool darkSuffix;
    std::string rootname;  ///< Name without any putative -dark suffix
};
static ThemeProperties getThemeProperties(GtkWidget* w) {
    xoj::util::OwnedCString name;
    [[maybe_unused]] bool useEnv = false;
    // Gtk prioritizes GTK_THEME over GtkSettings content
    // cf https://gitlab.gnome.org/GNOME/gtk/blob/90d84a2af8b367bd5a5312b3fa3b67563462c0ef/gtk/gtksettings.c#L1567-L1622
    if (auto* p = g_getenv("GTK_THEME")) {
        *(name.contentReplacer()) = g_strdup(p);
        useEnv = true;
    } else {
        g_object_get(gtk_widget_get_settings(w), "gtk-theme-name", name.contentReplacer(), nullptr);
    }

    // Try to figure out if the theme is dark or light
    // Some themes handle their dark variant via "gtk-application-prefer-dark-theme" while other just append "-dark"
    const std::regex nameparser("([a-zA-Z-]+?)([:-][dD]ark)?");
    std::cmatch sm;
    std::regex_match(name.get(), sm, nameparser);

    ThemeProperties props;
    if (sm.size() < 3) {
        g_warning("Fails to extract theme root name from: \"%s\"", name.get());
        props.rootname = name.get();
        props.darkSuffix = false;
    } else {
        props.rootname = sm[1];
        props.darkSuffix = sm[2].length() > 0;
    }
    gboolean dark = false;

#ifdef __APPLE__
    if (!useEnv) {
        CFStringRef interfaceStyle =
                (CFStringRef)CFPreferencesCopyAppValue(CFSTR("AppleInterfaceStyle"), kCFPreferencesCurrentApplication);
        if (interfaceStyle) {
            char buffer[128];
            if (CFStringGetCString(interfaceStyle, buffer, sizeof(buffer), kCFStringEncodingUTF8)) {
                std::string style = buffer;
                if (auto pos = style.find("Dark"); pos != std::string::npos) {
                    dark = true;
                }
            }
        }
    }
#else
    g_object_get(gtk_widget_get_settings(w), "gtk-application-prefer-dark-theme", &dark, nullptr);
#endif

    g_debug("Extracted theme info: Name = %s, rootname = %s, dark = %s", name.get(), props.rootname.c_str(),
            dark ? "true" : "false");

    props.dark = props.darkSuffix || dark;  // Some themes handle their dark variant via this setting

    return props;
}

void MainWindow::updateColorscheme() {
    g_signal_handlers_block_by_func(gtk_widget_get_settings(this->window),
                                    reinterpret_cast<gpointer>(G_CALLBACK(themeCallback)), this);
    auto variant = control->getSettings()->getThemeVariant();
    if (variant == THEME_VARIANT_USE_SYSTEM) {
        gtk_settings_reset_property(gtk_widget_get_settings(this->window), "gtk-application-prefer-dark-theme");
        if (modifiedGtkSettingsTheme) {
            // Some bug in Gtk makes an infinite loop despite us blocking the signals
            gtk_settings_reset_property(gtk_widget_get_settings(this->window), "gtk-theme-name");
            modifiedGtkSettingsTheme = false;
        }
    }
    auto props = getThemeProperties(this->window);

    this->darkMode = (props.dark && variant != THEME_VARIANT_FORCE_LIGHT) || variant == THEME_VARIANT_FORCE_DARK;

    // Set up icons
    {
        const auto uiPath = this->getGladeSearchPath()->getFirstSearchPath();
        const auto lightColorIcons = (uiPath / "iconsColor-light");
        const auto darkColorIcons = (uiPath / "iconsColor-dark");
        const auto lightLucideIcons = (uiPath / "iconsLucide-light");
        const auto darkLucideIcons = (uiPath / "iconsLucide-dark");

        // icon load order from lowest priority to highest priority
        std::vector<fs::path> iconLoadOrder = {};
        const auto chosenTheme = control->getSettings()->getIconTheme();
        switch (chosenTheme) {
            case ICON_THEME_COLOR:
                iconLoadOrder = {darkLucideIcons, lightLucideIcons, darkColorIcons, lightColorIcons};
                break;
            case ICON_THEME_LUCIDE:
                iconLoadOrder = {darkColorIcons, lightColorIcons, darkLucideIcons, lightLucideIcons};
                break;
            default:
                g_message("Unknown icon theme!");
        }

        if (this->darkMode) {
            for (size_t i = 0; 2 * i + 1 < iconLoadOrder.size(); ++i) {
                std::swap(iconLoadOrder[2 * i], iconLoadOrder[2 * i + 1]);
            }
        }

        for (auto& p: iconLoadOrder) {
            gtk_icon_theme_prepend_search_path(gtk_icon_theme_get_default(), char_cast(p.u8string().c_str()));
        }
    }

    GtkStyleContext* context = gtk_widget_get_style_context(GTK_WIDGET(this->window));

    if (this->darkMode) {
        gtk_style_context_add_class(context, "darkMode");
        g_object_set(gtk_widget_get_settings(this->window), "gtk-application-prefer-dark-theme", true, nullptr);
    } else {
        gtk_style_context_remove_class(context, "darkMode");
        g_object_set(gtk_widget_get_settings(this->window), "gtk-application-prefer-dark-theme", false, nullptr);
        if (props.darkSuffix) {  // The active theme is all dark. Remove the trailing "-dark"
            g_object_set(gtk_widget_get_settings(this->window), "gtk-theme-name", props.rootname.c_str(), nullptr);
            modifiedGtkSettingsTheme = true;
        }
    }

    {
        gchar* name = nullptr;
        g_object_get(gtk_widget_get_settings(this->window), "gtk-theme-name", &name, nullptr);
        g_debug("Theme name: %s", name);
        g_debug("Modified in GtkSettings: %s", modifiedGtkSettingsTheme ? "true" : "false");
        g_free(name);
        gboolean gtkdark = true;
        g_object_get(gtk_widget_get_settings(this->window), "gtk-application-prefer-dark-theme", &gtkdark, nullptr);
        g_debug("Theme variant: %s", gtkdark ? "dark" : "light");
        g_debug("Icon theme: %s", iconThemeToString(control->getSettings()->getIconTheme()));
    }
    g_signal_handlers_unblock_by_func(gtk_widget_get_settings(this->window), reinterpret_cast<gpointer>(themeCallback),
                                      this);
}

void MainWindow::initXournalWidget() {
    winXournal = gtk_scrolled_window_new();

    setGtkTouchscreenScrollingForDeviceMapping();

    gtk_box_append(GTK_BOX(get("boxContents")), winXournal);

    GtkWidget* vpXournal = gtk_viewport_new(nullptr, nullptr);

    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(winXournal), vpXournal);

    scrollHandling = std::make_unique<ScrollHandling>(GTK_SCROLLED_WINDOW(winXournal));

    this->xournal = std::make_unique<XournalView>(vpXournal, control, scrollHandling.get());
    keepScrollbarsFromPen(winXournal, this->xournal.get());

    // Suppress GTK popup-menu & Win32 WM_CONTEXTMENU / WM_SYSCOMMAND system menu over canvas
    auto suppressPopup = G_CALLBACK(+[](GtkWidget*, gpointer) -> gboolean { return TRUE; });
    g_signal_connect(winXournal, "popup-menu", suppressPopup, nullptr);
    g_signal_connect(vpXournal, "popup-menu", suppressPopup, nullptr);
    zournal::win32::installCanvasContextMenuGuard(this->window, this->xournal->getWidget());
    zournal::win32::installDial(this->window, this->xournal->getDialControl());

    control->getZoomControl()->initZoomHandler(this->window, winXournal, xournal.get(), control);
    gtk_widget_show_all(winXournal);

    scrollHandling->init(this->xournal->getWidget(), this->xournal->getLayout());
}

void MainWindow::setGtkTouchscreenScrollingForDeviceMapping() {
    InputDeviceClass touchscreenClass =
            DeviceListHelper::getSourceMapping(GDK_SOURCE_TOUCHSCREEN, this->getControl()->getSettings());

    setGtkTouchscreenScrollingEnabled(touchscreenClass == INPUT_DEVICE_TOUCHSCREEN &&
                                      !control->getSettings()->getTouchDrawingEnabled());
}

void MainWindow::setGtkTouchscreenScrollingEnabled(bool enabled) {
    if (!control->getSettings()->getGtkTouchInertialScrollingEnabled()) {
        enabled = false;
    }
    gtk_scrolled_window_set_kinetic_scrolling(GTK_SCROLLED_WINDOW(winXournal), enabled);
}

auto MainWindow::getLayout() const -> Layout* { return this->xournal->getLayout(); }

auto MainWindow::getNegativeXournalWidgetPos() const -> xoj::util::Point<double> {
    return Util::toWidgetCoords(this->winXournal, xoj::util::Point{0.0, 0.0});
}

auto cancellable_cancel(GCancellable* cancel) -> bool {
    g_cancellable_cancel(cancel);

    g_warning("Timeout... Cancel loading URL");

    return false;
}

void MainWindow::dragDataRecived(GtkWidget* widget, GdkDragContext* dragContext, gint x, gint y, GtkSelectionData* data,
                                 guint info, guint time, MainWindow* win) {
    GtkWidget* source = gtk_drag_get_source_widget(dragContext);
    if (source && widget == gtk_widget_get_toplevel(source)) {
        gtk_drag_finish(dragContext, false, false, time);
        return;
    }

    guchar* text = gtk_selection_data_get_text(data);
    if (text) {
        win->control->clipboardPasteText(reinterpret_cast<const char*>(text));

        g_free(text);
        gtk_drag_finish(dragContext, true, false, time);
        return;
    }

    xoj::util::GObjectSPtr<GdkPixbuf> image(gtk_selection_data_get_pixbuf(data), xoj::util::adopt);
    if (image) {
        win->control->clipboardPasteImage(image.get());

        gtk_drag_finish(dragContext, true, false, time);
        return;
    }

    gchar** uris = gtk_selection_data_get_uris(data);
    if (uris) {
        for (int i = 0; uris[i] != nullptr; i++) {
            const char* uri = uris[i];

            xoj::util::GObjectSPtr<GFile> file(g_file_new_for_uri(uri), xoj::util::adopt);
            fs::path droppedPath = Util::fromGFile(file.get());
            if (!droppedPath.empty()) {
                std::string ext(char_cast(droppedPath.extension().u8string()));
                std::transform(ext.begin(), ext.end(), ext.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                if (ext == ".pdf" || ext == ".xopp" || ext == ".xoj" || ext == ".xopt") {
                    win->control->openFileInTab(std::move(droppedPath));
                    continue;
                }
            }

            if (i >= 3) {
                continue;
            }

            GCancellable* cancel = g_cancellable_new();
            auto cancelTimeout = g_timeout_add(3000, xoj::util::wrap_for_once_v<cancellable_cancel>, cancel);

            GError* err = nullptr;
            GFileInputStream* in = g_file_read(file.get(), cancel, &err);
            if (g_cancellable_is_cancelled(cancel)) {
                continue;
            }

            if (err == nullptr) {
                xoj::util::GObjectSPtr<GdkPixbuf> pixbuf(
                        gdk_pixbuf_new_from_stream(G_INPUT_STREAM(in), cancel, nullptr), xoj::util::adopt);
                if (g_cancellable_is_cancelled(cancel)) {
                    continue;
                }
                g_input_stream_close(G_INPUT_STREAM(in), cancel, nullptr);
                if (g_cancellable_is_cancelled(cancel)) {
                    continue;
                }

                if (pixbuf) {
                    win->control->clipboardPasteImage(pixbuf.get());
                }
            } else {
                g_error_free(err);
            }

            if (!g_cancellable_is_cancelled(cancel)) {
                g_source_remove(cancelTimeout);
            }
            g_object_unref(cancel);
        }

        gtk_drag_finish(dragContext, true, false, time);

        g_strfreev(uris);
        return;
    }

    gtk_drag_finish(dragContext, false, false, time);
}

auto MainWindow::getControl() const -> Control* { return control; }

void MainWindow::updateScrollbarSidebarPosition() {
    // Part 1: update scrollbar position
    if (winXournal != nullptr) {
        GtkScrolledWindow* scrolledWindow = GTK_SCROLLED_WINDOW(winXournal);

        ScrollbarHideType type = this->getControl()->getSettings()->getScrollbarHideType();

        bool scrollbarOnLeft = control->getSettings()->isScrollbarOnLeft();
        if (scrollbarOnLeft) {
            gtk_scrolled_window_set_placement(scrolledWindow, GTK_CORNER_TOP_RIGHT);
        } else {
            gtk_scrolled_window_set_placement(scrolledWindow, GTK_CORNER_TOP_LEFT);
        }

        gtk_widget_set_visible(gtk_scrolled_window_get_hscrollbar(scrolledWindow), !(type & SCROLLBAR_HIDE_HORIZONTAL));
        gtk_widget_set_visible(gtk_scrolled_window_get_vscrollbar(scrolledWindow), !(type & SCROLLBAR_HIDE_VERTICAL));

        gtk_scrolled_window_set_overlay_scrolling(scrolledWindow,
                                                  !control->getSettings()->isScrollbarFadeoutDisabled());
    }

    // Part 2: update sidebar position
    GtkPaned* paned = GTK_PANED(this->panedContainerWidget.get());

    // Allocation is reset when we switch up the contained elements. Fetch the
    // width here in case we need it afterwards.
    int contentWidth = gtk_widget_get_width(this->boxContainerWidget.get());

    bool sidebarRight = control->getSettings()->isSidebarOnRight();
    if (sidebarRight != (gtk_paned_get_child2(paned) == this->sidebarWidget.get())) {
        // switch sidebar and main content
        GtkWidget* sidebar = this->sidebarWidget.get();
        GtkWidget* mainContent = this->sidebarVisible ? this->mainContentWidget.get() : nullptr;
#if GTK_MAJOR_VERSION == 3
        if (this->sidebarVisible) {
            gtk_container_remove(GTK_CONTAINER(paned), sidebar);
            gtk_container_remove(GTK_CONTAINER(paned), mainContent);

            if (sidebarRight) {
                gtk_paned_pack1(paned, mainContent, true, false);
                gtk_paned_pack2(paned, sidebar, false, false);
            } else {
                gtk_paned_pack1(paned, sidebar, false, false);
                gtk_paned_pack2(paned, mainContent, true, false);
            }
        } else {
            // The sidebar is hidden. That means the paned widget only contains the
            // sidebar while the main contents are shown alone in the box container.
            gtk_container_remove(GTK_CONTAINER(paned), sidebar);

            if (sidebarRight) {
                gtk_paned_pack2(paned, sidebar, false, false);
            } else {
                gtk_paned_pack1(paned, sidebar, false, false);
            }
        }
#else
        gtk_paned_set_start_child(paned, nullptr);
        gtk_paned_set_end_child(paned, nullptr);
        if (sidebarRight) {
            gtk_paned_set_start_child(paned, mainContent);
            gtk_paned_set_resize_start_child(paned, true);
            gtk_paned_set_shrink_start_child(paned, false);
            gtk_paned_set_end_child(paned, sidebar);
            gtk_paned_set_resize_end_child(paned, false);
            gtk_paned_set_shrink_end_child(paned, false);
        } else {
            gtk_paned_set_end_child(paned, mainContent);
            gtk_paned_set_resize_end_child(paned, true);
            gtk_paned_set_shrink_end_child(paned, false);
            gtk_paned_set_start_child(paned, sidebar);
            gtk_paned_set_resize_start_child(paned, false);
            gtk_paned_set_shrink_start_child(paned, false);
        }
#endif
    }

    if (this->sidebarVisible) {
        updatePanedPosition(contentWidth);
    }
}

auto MainWindow::deleteEventCallback(GtkWidget* widget, GdkEvent* event, Control* control) -> bool {
    control->quit();

    return true;
}

void MainWindow::setSidebarVisible(bool visible) {
    if (!visible && (this->control->getSidebar() != nullptr)) {
        this->control->getSidebar()->saveSize();
    }

    if (visible != this->sidebarVisible) {
        // Due to a GTK bug, we can't just hide the sidebar widget in the GtkPaned.
        // If we do this, we create a dead region where the pane separator was previously.
        // In this region, we can't use the touchscreen to start horizontal strokes.
        // As such:
        if (!visible) {
            // hide sidebar
#if GTK_MAJOR_VERSION == 3
            gtk_container_remove(GTK_CONTAINER(panedContainerWidget.get()), mainContentWidget.get());
#else
            if (control->getSettings()->isSidebarOnRight()) {
                gtk_paned_set_start_child(GTK_PANED(panedContainerWidget.get()), nullptr);
            } else {
                gtk_paned_set_end_child(GTK_PANED(panedContainerWidget.get()), nullptr);
            }
#endif
            gtk_box_remove(GTK_BOX(boxContainerWidget.get()), panedContainerWidget.get());
            gtk_box_append(GTK_BOX(boxContainerWidget.get()), mainContentWidget.get());
            this->sidebarVisible = false;
        } else {
            // show sidebar

            // Allocation is reset when we switch up the contained elements. Fetch the
            // width here in case we need it afterwards.
            int contentWidth = gtk_widget_get_width(boxContainerWidget.get());

            gtk_box_remove(GTK_BOX(boxContainerWidget.get()), mainContentWidget.get());

#if GTK_MAJOR_VERSION == 3
            if (control->getSettings()->isSidebarOnRight()) {
                gtk_paned_pack1(GTK_PANED(panedContainerWidget.get()), mainContentWidget.get(), true, false);
            } else {
                gtk_paned_pack2(GTK_PANED(panedContainerWidget.get()), mainContentWidget.get(), true, false);
            }
#else
            if (control->getSettings()->isSidebarOnRight()) {
                gtk_paned_set_start_child(GTK_PANED(panedContainerWidget.get()), mainContentWidget.get());
            } else {
                gtk_paned_set_end_child(GTK_PANED(panedContainerWidget.get()), mainContentWidget.get());
            }
#endif

            gtk_box_append(GTK_BOX(boxContainerWidget.get()), panedContainerWidget.get());
            this->sidebarVisible = true;

            updatePanedPosition(contentWidth);
        }
    }

    gtk_widget_set_visible(sidebarWidget.get(), visible);
}

/**
 * Invert the position of the paned widget and disconnect from the signal.
 * @param handlerId should be the ID of the signal handler that should be disconnected.
 */
static void invertPanedPosition(GtkWidget* widget, GtkAllocation* allocation, gulong* handlerId) {
    int newDividerPos = allocation->width - gtk_paned_get_position(GTK_PANED(widget));
    gtk_paned_set_position(GTK_PANED(widget), newDividerPos);

    // We only need to switch the position once, so disconnect the signal right away.
    g_signal_handler_disconnect(widget, *handlerId);
}

void MainWindow::updatePanedPosition(int contentWidth) {
    if (!this->control->getSettings()->isSidebarOnRight()) {
        // Sidebar is on the left side.
        gtk_paned_set_position(GTK_PANED(this->panedContainerWidget.get()),
                               this->control->getSettings()->getSidebarWidth());
    } else {
        // Sidebar is on the right side.
        if (contentWidth > 0) {
            int dividerPos = contentWidth - this->control->getSettings()->getSidebarWidth();
            gtk_paned_set_position(GTK_PANED(this->panedContainerWidget.get()), dividerPos);
        } else {
            // Allocation is unkown (window hasn't been shown yet). We have to wait for the signal.
            // Set position as if the sidebar was on the left side, and let the signal handler
            // simply invert the position when the allocation is known.
            gtk_paned_set_position(GTK_PANED(this->panedContainerWidget.get()),
                                   this->control->getSettings()->getSidebarWidth());
            gulong* signal_id = new gulong{};
            *signal_id = g_signal_connect_data(
                    this->panedContainerWidget.get(), "size-allocate",
                    xoj::util::wrap_for_g_callback_v<invertPanedPosition>, signal_id,
                    [](gpointer d, GClosure*) { delete reinterpret_cast<gulong*>(d); }, GConnectFlags(0));
        }
    }
}

void MainWindow::setToolbarVisible(bool visible) {
    Settings* settings = control->getSettings();

    settings->setToolbarVisible(visible);
    setToolbarVisibleNoSave(visible);
}

void MainWindow::setToolbarVisibleNoSave(bool visible) {
    for (auto& w: this->toolbarWidgets) {
        if (!visible || (gtk_toolbar_get_n_items(GTK_TOOLBAR(w.get())) != 0)) {
            gtk_widget_set_visible(w.get(), visible);
        }
    }
}

void MainWindow::setTabBarVisible(bool visible) {
    if (this->tabBar) {
        this->tabBar->setVisible(visible);
    }
}

namespace {
GtkWidget* findFirstFocusableButton(GtkWidget* root, bool preferChecked) {
    if (!root || !gtk_widget_get_visible(root) || !gtk_widget_get_sensitive(root)) {
        return nullptr;
    }
    if (GTK_IS_BUTTON(root) && gtk_widget_get_can_focus(root)) {
        if (!preferChecked || (GTK_IS_TOGGLE_BUTTON(root) && gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(root)))) {
            return root;
        }
    }
    if (GTK_IS_CONTAINER(root)) {
        GList* children = gtk_container_get_children(GTK_CONTAINER(root));
        GtkWidget* found = nullptr;
        for (GList* it = children; it != nullptr; it = it->next) {
            found = findFirstFocusableButton(GTK_WIDGET(it->data), preferChecked);
            if (found) {
                break;
            }
        }
        g_list_free(children);
        return found;
    }
    return nullptr;
}
}  // namespace

bool MainWindow::focusLeftToolbarForKeyboard() {
    GtkWidget* tbLeft1 = get("tbLeft1");
    if (!tbLeft1 || !gtk_widget_get_visible(tbLeft1)) {
        return false;
    }
    GtkWidget* target = findFirstFocusableButton(tbLeft1, true);
    if (!target) {
        target = findFirstFocusableButton(tbLeft1, false);
    }
    if (target) {
        gtk_widget_grab_focus(target);
        return true;
    }
    return false;
}

bool MainWindow::isTextFieldFocused() const {
    GtkWidget* focused = gtk_window_get_focus(GTK_WINDOW(this->window));
    return focused && (GTK_IS_EDITABLE(focused) || GTK_IS_TEXT_VIEW(focused));
}

bool MainWindow::handleUnusedKey(guint keyval, GdkEvent* event) {
    if (this->isTextFieldFocused()) {
        return false;
    }
    GtkWidget* focused = gtk_window_get_focus(GTK_WINDOW(this->window));
    GtkWidget* grab = gtk_grab_get_current();

    if (keyval == GDK_KEY_Escape) {
        if (grab) {
            if (GTK_IS_POPOVER(grab)) {
                gtk_popover_popdown(GTK_POPOVER(grab));
                return true;
            }
            return false;
        }
        if (focused && gtk_widget_is_ancestor(focused, this->sidebarWidget.get())) {
            this->xournal->requestFocus();
            return true;
        }
        return this->control->leaveFullscreen();
    }

    // The same keys as on the page, e.g. after a click on a page preview. The page itself has already seen them.
    if (!grab && focused != this->xournal->getWidget() && isToolKey(keyval)) {
        return this->xournal->onKeyPressEvent(KeyEvent{keyval, static_cast<GdkModifierType>(0), event});
    }
    return false;
}

bool MainWindow::isLeftToolbarFocused() const {
    GtkWidget* tbLeft1 = const_cast<MainWindow*>(this)->get("tbLeft1");
    if (!tbLeft1 || !this->window) {
        return false;
    }
    GtkWidget* focused = gtk_window_get_focus(GTK_WINDOW(this->window));
    return focused && gtk_widget_is_ancestor(focused, tbLeft1);
}

void MainWindow::setMenubarVisible(bool visible) {
    gtk_application_window_set_show_menubar(GTK_APPLICATION_WINDOW(this->getWindow()), visible);
}

void MainWindow::setMaximized(bool maximized) { this->maximized = maximized; }

auto MainWindow::isMaximized() const -> bool { return this->maximized; }

auto MainWindow::setFullscreen(bool enabled) const -> void {
    if (enabled) {
        gtk_window_fullscreen(GTK_WINDOW(this->getWindow()));
    } else {
        gtk_window_unfullscreen(GTK_WINDOW(this->getWindow()));
    }
}

auto MainWindow::isDarkTheme() const -> bool { return this->darkMode; }

auto MainWindow::getXournal() const -> XournalView* { return xournal.get(); }

auto MainWindow::windowMaximizedCallback(GObject* window, GParamSpec*, MainWindow* win) -> void {
    win->setMaximized(gtk_window_is_maximized(GTK_WINDOW(window)));
}

void MainWindow::toolbarSelected(const std::string& id) {
    const auto& toolbars = toolbar->getModel()->getToolbars();
    auto it = std::find_if(toolbars.begin(), toolbars.end(), [&](const auto& d) { return d->getId() == id; });
    toolbarSelected(it == toolbars.end() ? nullptr : it->get());
}

void MainWindow::toolbarSelected(ToolbarData* d) {
    if (!d || this->selectedToolbar == d) {
        return;
    }

    Settings* settings = control->getSettings();
    settings->setSelectedToolbar(d->getId());

    this->clearToolbar();
    this->loadToolbar(d);
}

auto MainWindow::clearToolbar() -> const ToolbarData* {
    if (this->selectedToolbar != nullptr) {
        for (size_t i = 0; i < TOOLBAR_DEFINITIONS_LEN; i++) {
            ToolMenuHandler::unloadToolbar(this->toolbarWidgets[i].get());
        }

        this->toolbar->freeDynamicToolbarItems();
    }
    return std::exchange(this->selectedToolbar, nullptr);
}

void MainWindow::loadToolbar(ToolbarData* d) {
    this->selectedToolbar = d;

    for (size_t i = 0; i < TOOLBAR_DEFINITIONS_LEN; i++) {
        this->toolbar->load(d, this->toolbarWidgets[i].get(), TOOLBAR_DEFINITIONS[i].propName,
                            TOOLBAR_DEFINITIONS[i].horizontal);
    }

    this->floatingToolbox->flagRecalculateSizeRequired();
}

void MainWindow::reloadToolbars() {
    ToolbarData* d = getSelectedToolbar();
    this->clearToolbar();
    this->toolbarSelected(d);
}

auto MainWindow::getSelectedToolbar() const -> ToolbarData* { return this->selectedToolbar; }

auto MainWindow::getToolbarWidgets() const -> const ToolbarWidgetArray& { return toolbarWidgets; }

auto MainWindow::getToolbarName(GtkToolbar* toolbar) const -> const char* {
    for (size_t i = 0; i < TOOLBAR_DEFINITIONS_LEN; i++) {
        if (static_cast<void*>(this->toolbarWidgets[i].get()) == static_cast<void*>(toolbar)) {
            return TOOLBAR_DEFINITIONS[i].propName;
        }
    }

    return "";
}

void MainWindow::setDynamicallyGeneratedSubmenuDisabled(bool disabled) { menubar->setDisabled(disabled); }

void MainWindow::updateToolbarMenu() {
    menubar->getToolbarSelectionSubmenu().update(toolbar.get(), this->selectedToolbar);
}

void MainWindow::createToolbar() {
    toolbarSelected(control->getSettings()->getSelectedToolbar());

    this->control->getScheduler()->unblockRerenderZoom();
}

void MainWindow::updatePageNumbers(size_t page, size_t pagecount, size_t pdfpage) {
    toolbar->setPageInfo(page, pagecount, pdfpage);
}

auto MainWindow::getMenubar() const -> Menubar* { return menubar.get(); }

void MainWindow::show(GtkWindow* parent) {
    gtk_widget_show(this->window);
    zournal::win32::applyDarkTitlebar(this->window);
}

void MainWindow::setUndoDescription(const string& description) { menubar->setUndoDescription(description); }

void MainWindow::setRedoDescription(const string& description) { menubar->setRedoDescription(description); }

auto MainWindow::getToolbarModel() const -> ToolbarModel* { return this->toolbar->getModel(); }

auto MainWindow::getToolMenuHandler() const -> ToolMenuHandler* { return this->toolbar.get(); }

void MainWindow::loadMainCSS(GladeSearchpath* gladeSearchPath, const gchar* cssFilename) {
    auto filepath = gladeSearchPath->findFile("", cssFilename);
    xoj::util::GObjectSPtr<GtkCssProvider> provider(gtk_css_provider_new(), xoj::util::adopt);
    gtk_css_provider_load_from_path(provider.get(), char_cast(filepath.u8string().c_str()), nullptr);
    gtk_style_context_add_provider_for_screen(gdk_screen_get_default(), GTK_STYLE_PROVIDER(provider.get()),
                                              GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
}

void MainWindow::updateThemeStyling(const zournal::themes::PdfThemeDefinition& theme) {
    if (!this->themeCssProvider) {
        this->themeCssProvider.reset(gtk_css_provider_new(), xoj::util::adopt);
        gtk_style_context_add_provider_for_screen(gdk_screen_get_default(),
                                                  GTK_STYLE_PROVIDER(this->themeCssProvider.get()),
                                                  GTK_STYLE_PROVIDER_PRIORITY_APPLICATION + 1);
    }
    auto toHex = [](Color c) {
        char buf[16];
        std::snprintf(buf, sizeof(buf), "#%02x%02x%02x", static_cast<unsigned>(c.red),
                      static_cast<unsigned>(c.green), static_cast<unsigned>(c.blue));
        return std::string(buf);
    };
    const std::string surr = toHex(theme.surroundBg);
    const std::string border = toHex(theme.borderColor);
    const std::string css =
            "#sidebar, #sidebarContents, #sidebarContents scrolledwindow, #sidebarContents fixed {\n"
            "  background-color: " + surr + ";\n"
            "}\n"
            "#sidebar {\n"
            "  border-right: 1px solid rgba(255, 255, 255, 0.08);\n"
            "}\n"
            "#zournalTabBar {\n"
            "  background-color: " + surr + ";\n"
            "}\n"
            "#zournalTabBar .zournal-tab.active {\n"
            "  border-top: 2px solid " + border + ";\n"
            "}\n";
    gtk_css_provider_load_from_data(this->themeCssProvider.get(), css.c_str(), static_cast<gssize>(css.size()),
                                    nullptr);
}

PdfFloatingToolbox* MainWindow::getPdfToolbox() const { return this->pdfFloatingToolBox.get(); }

FloatingToolbox* MainWindow::getFloatingToolbox() const { return this->floatingToolbox.get(); }

void MainWindow::setDPI() const {
    if (auto dpi = this->getControl()->getSettings()->getDisplayDpi(); dpi == -1) {
        auto res = xoj::util::gtk::getWidgetDPI(this->window);
        this->getControl()->getZoomControl()->setZoom100Value(res.value_or(Util::DPI_NORMALIZATION_FACTOR) /
                                                              Util::DPI_NORMALIZATION_FACTOR);
    } else {
        this->getControl()->getZoomControl()->setZoom100Value(dpi / Util::DPI_NORMALIZATION_FACTOR);
    }
}
