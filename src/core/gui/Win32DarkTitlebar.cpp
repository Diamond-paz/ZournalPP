#include "Win32DarkTitlebar.h"

#ifdef _WIN32

#include <atomic>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <dwmapi.h>
#include <gdk/gdkwin32.h>

namespace zournal::win32 {

namespace {

constexpr DWORD kDwmwaUseImmersiveDarkModeBefore20H1 = 19;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
constexpr DWORD kDwmwaBorderColor = 34;
constexpr DWORD kDwmwaCaptionColor = 35;
constexpr DWORD kDwmwaTextColor = 36;

void applyDarkAttributesToHwnd(HWND hwnd) {
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }

    const BOOL useDark = TRUE;
    if (FAILED(DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkMode, &useDark, sizeof(useDark)))) {
        DwmSetWindowAttribute(hwnd, kDwmwaUseImmersiveDarkModeBefore20H1, &useDark, sizeof(useDark));
    }

    const COLORREF captionBlack = RGB(0, 0, 0);
    const COLORREF textWhite = RGB(255, 255, 255);
    const COLORREF borderDark = RGB(28, 28, 28);

    DwmSetWindowAttribute(hwnd, kDwmwaCaptionColor, &captionBlack, sizeof(captionBlack));
    DwmSetWindowAttribute(hwnd, kDwmwaTextColor, &textWhite, sizeof(textWhite));
    DwmSetWindowAttribute(hwnd, kDwmwaBorderColor, &borderDark, sizeof(borderDark));

    // Apply embedded Zournal++ EXE icon (resource 0) to every window titlebar/taskbar button
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (hInst) {
        HICON bigIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(0), IMAGE_ICON,
                                                      GetSystemMetrics(SM_CXICON), GetSystemMetrics(SM_CYICON), 0));
        HICON smIcon = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(0), IMAGE_ICON,
                                                     GetSystemMetrics(SM_CXSMICON), GetSystemMetrics(SM_CYSMICON), 0));
        if (bigIcon) {
            SendMessageW(hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(bigIcon));
        }
        if (smIcon) {
            SendMessageW(hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(smIcon));
        }
    }

    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
}

gboolean windowSignalHook(GSignalInvocationHint*, guint, const GValue* paramValues, gpointer) {
    if (!paramValues) {
        return TRUE;
    }
    GObject* obj = static_cast<GObject*>(g_value_get_object(&paramValues[0]));
    if (obj && GTK_IS_WINDOW(obj)) {
        GtkWidget* widget = GTK_WIDGET(obj);
        applyDarkTitlebar(widget);
        // Also run once on idle in case the Win32 native frame finishes subclassing right after map.
        g_object_ref(widget);
        g_idle_add(
                [](gpointer data) -> gboolean {
                    auto* w = GTK_WIDGET(data);
                    if (GTK_IS_WINDOW(w) && gtk_widget_get_realized(w)) {
                        applyDarkTitlebar(w);
                    }
                    g_object_unref(w);
                    return G_SOURCE_REMOVE;
                },
                widget);
    }
    return TRUE;
}

}  // namespace

void applyDarkTitlebar(GtkWidget* window) {
    if (!window || !GTK_IS_WINDOW(window) || !gtk_widget_get_realized(window)) {
        return;
    }
    GdkWindow* gdkWin = gtk_widget_get_window(window);
    if (!gdkWin) {
        return;
    }
    HWND hwnd = reinterpret_cast<HWND>(GDK_WINDOW_HWND(gdkWin));
    applyDarkAttributesToHwnd(hwnd);
}

void installGlobalDarkTitlebarHook() {
    static std::atomic<bool> installed{false};
    if (installed.exchange(true)) {
        return;
    }

    // Ensure GtkWidget / GtkWindow GTypes and their signals are registered.
    gpointer winClass = g_type_class_ref(GTK_TYPE_WINDOW);
    const guint realizeId = g_signal_lookup("realize", GTK_TYPE_WIDGET);
    const guint mapId = g_signal_lookup("map", GTK_TYPE_WIDGET);

    if (realizeId != 0) {
        g_signal_add_emission_hook(realizeId, 0, windowSignalHook, nullptr, nullptr);
    }
    if (mapId != 0) {
        g_signal_add_emission_hook(mapId, 0, windowSignalHook, nullptr, nullptr);
    }
    g_type_class_unref(winClass);
}

void bringWindowToForeground(GtkWidget* window) {
    if (!window || !GTK_IS_WINDOW(window)) {
        return;
    }
    gtk_window_present(GTK_WINDOW(window));
    if (!gtk_widget_get_realized(window)) {
        return;
    }
    GdkWindow* gdkWin = gtk_widget_get_window(window);
    if (!gdkWin) {
        return;
    }
    HWND hwnd = reinterpret_cast<HWND>(GDK_WINDOW_HWND(gdkWin));
    if (!hwnd || !IsWindow(hwnd)) {
        return;
    }
    if (IsIconic(hwnd)) {
        ShowWindow(hwnd, SW_RESTORE);
    }
    HWND fg = GetForegroundWindow();
    DWORD fgThread = fg ? GetWindowThreadProcessId(fg, nullptr) : 0;
    DWORD curThread = GetCurrentThreadId();
    if (fgThread && fgThread != curThread) {
        AttachThreadInput(fgThread, curThread, TRUE);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
        AttachThreadInput(fgThread, curThread, FALSE);
    } else {
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
    }
}

}  // namespace zournal::win32

#else

namespace zournal::win32 {
void applyDarkTitlebar(GtkWidget*) {}
void installGlobalDarkTitlebarHook() {}
void bringWindowToForeground(GtkWidget* window) {
    if (window && GTK_IS_WINDOW(window)) {
        gtk_window_present(GTK_WINDOW(window));
    }
}
}  // namespace zournal::win32

#endif
