#include "Win32DarkTitlebar.h"

#ifdef _WIN32

#include <atomic>
#include <cstdint>
#include <cstdlib>
#include <utility>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <gdk/gdkwin32.h>

#include "gui/inputdevices/DialControl.h"  // for handleDialMessage
#include "gui/inputdevices/PenTablet.h"    // for recordPenTablet

namespace zournal::win32 {

namespace {

constexpr DWORD kDwmwaUseImmersiveDarkModeBefore20H1 = 19;
constexpr DWORD kDwmwaUseImmersiveDarkMode = 20;
constexpr DWORD kDwmwaBorderColor = 34;
constexpr DWORD kDwmwaCaptionColor = 35;
constexpr DWORD kDwmwaTextColor = 36;

const wchar_t* kPropOrigWndProc = L"ZournalOrigWndProc";
const wchar_t* kPropCanvasWidget = L"ZournalCanvasWidget";

std::atomic<uint64_t> gLastStylusRightBtnTickMs{0};
std::atomic<uint64_t> gLastPenTickMs{0};

bool isRecent(const std::atomic<uint64_t>& tick, uint64_t maxAgeMs) {
    const uint64_t last = tick.load(std::memory_order_acquire);
    return last != 0 && GetTickCount64() - last < maxAgeMs;
}

bool isRecentStylusRightButton() { return isRecent(gLastStylusRightBtnTickMs, 600); }

bool isScreenPointOverCanvas(GtkWidget* canvas, int screenX, int screenY) {
    if (!canvas || !GTK_IS_WIDGET(canvas) || !gtk_widget_get_realized(canvas)) {
        return false;
    }
    GtkWidget* window = gtk_widget_get_toplevel(canvas);
    gint x = 0;
    gint y = 0;
    if (!GTK_IS_WINDOW(window) || !gtk_widget_get_window(window) ||
        !gtk_widget_translate_coordinates(canvas, window, 0, 0, &x, &y)) {
        return false;
    }
    // Not gdk_window_get_origin(): GTK counts from the corner of all screens together, Windows from the one of the main
    // screen. That is not the same if there is a screen to the left of it or above it.
    const int scale = gtk_widget_get_scale_factor(canvas);
    POINT corner{x * scale, y * scale};
    ClientToScreen(reinterpret_cast<HWND>(GDK_WINDOW_HWND(gtk_widget_get_window(window))), &corner);
    const int right = corner.x + gtk_widget_get_allocated_width(canvas) * scale;
    const int bottom = corner.y + gtk_widget_get_allocated_height(canvas) * scale;

    return screenX >= corner.x && screenX < right && screenY >= corner.y && screenY < bottom;
}

/// @return whether the right button of the mouse is down, no matter which program has got the click
bool isRightButtonDownAnywhere() {
    return GetAsyncKeyState(GetSystemMetrics(SM_SWAPBUTTON) ? VK_LBUTTON : VK_RBUTTON) < 0;
}

guint gRepeatedButton = 0;  ///< The timer that waits for the release
LPARAM gRepeatedAt = 0;     ///< The place on the page

/**
 * The button of the pen was pressed before the pen came to the page. Then its click has gone to another program, the one
 * below the mouse. Repeat it here, and the release as well.
 */
void repeatButtonHere(HWND hwnd, POINT pen) {
    constexpr guint INTERVAL = 15;
    if (gRepeatedButton != 0) {
        return;
    }
    ScreenToClient(hwnd, &pen);
    gRepeatedAt = MAKELPARAM(pen.x, pen.y);
    PostMessageW(hwnd, WM_RBUTTONDOWN, MK_RBUTTON, gRepeatedAt);
    gRepeatedButton = g_timeout_add(
            INTERVAL,
            [](gpointer data) -> gboolean {
                if (isRightButtonDownAnywhere()) {
                    return G_SOURCE_CONTINUE;
                }
                gRepeatedButton = 0;
                PostMessageW(static_cast<HWND>(data), WM_RBUTTONUP, 0, gRepeatedAt);
                return G_SOURCE_REMOVE;
            },
            hwnd);
}

/**
 * The mouse does not follow the pen, but Windows still uses the place where it was left, maybe above a toolbar or another
 * program: a button of the pen that the driver reports as a click of the mouse goes there. And with every key that is
 * pressed, Windows shows the cursor that belongs there for a moment instead of the one of the pen. So when the pen is used
 * on the page and the mouse is somewhere else, get it there. Once, because a pen may also just lie there.
 */
void bringMouseToPen(HWND hwnd, UINT msg, const POINTER_INFO& pen, GtkWidget* canvas) {
    constexpr LONG PEN_MOVED = 16;
    static bool arrived = false;  // The pen has just come near
    static POINT lastMouse{};
    static POINT lastPen{};  // Where the pen was when the mouse was used last

    if (msg == WM_POINTERENTER) {
        arrived = true;
    }
    // The page is larger than the part of it that is visible
    GtkWidget* visible = canvas && GTK_IS_WIDGET(canvas) ? gtk_widget_get_parent(canvas) : nullptr;
    const POINT pos = pen.ptPixelLocation;
    POINT mouse{};
    if ((msg != WM_POINTERUPDATE && msg != WM_POINTERDOWN) || !isScreenPointOverCanvas(visible, pos.x, pos.y) ||
        !GetCursorPos(&mouse)) {
        return;
    }
    if (!arrived && (mouse.x != lastMouse.x || mouse.y != lastMouse.y)) {
        lastMouse = mouse;
        lastPen = pos;
    }
    const bool used = arrived || msg == WM_POINTERDOWN || std::abs(pos.x - lastPen.x) > PEN_MOVED ||
                      std::abs(pos.y - lastPen.y) > PEN_MOVED;
    if (!used || GetCapture() != nullptr) {
        return;  // GTK captures the mouse for as long as a button is down that was pressed here
    }
    if (isRightButtonDownAnywhere() || GetAsyncKeyState(VK_LBUTTON) < 0) {
        if (isRightButtonDownAnywhere() &&
            GetWindowThreadProcessId(WindowFromPoint(mouse), nullptr) != GetCurrentThreadId()) {
            repeatButtonHere(hwnd, pos);
        }
        return;  // The other program also gets the release where it got the click
    }
    arrived = false;
    if (WindowFromPoint(mouse) != hwnd || !isScreenPointOverCanvas(visible, mouse.x, mouse.y)) {
        SetCursorPos(pos.x, pos.y);
        GetCursorPos(&mouse);
    }
    lastMouse = mouse;
    lastPen = pos;
}

/**
 * GTK captures the mouse when one of its buttons is pressed. If the pen has touched the page before the button is released,
 * GTK can forget to end that, and the next click in another window of the program would be lost.
 */
void endForgottenCapture(HWND hwnd, UINT msg, WPARAM buttons) {
    if ((msg != WM_LBUTTONUP && msg != WM_MBUTTONUP && msg != WM_RBUTTONUP && msg != WM_XBUTTONUP) ||
        (buttons & (MK_LBUTTON | MK_MBUTTON | MK_RBUTTON | MK_XBUTTON1 | MK_XBUTTON2)) != 0 || GetCapture() != hwnd) {
        return;
    }
    GdkDisplay* display = gdk_display_get_default();
    if (!gdk_display_device_is_grabbed(display, gdk_seat_get_pointer(gdk_display_get_default_seat(display)))) {
        ReleaseCapture();
    }
}

void trackPen(HWND hwnd, UINT msg, WPARAM wParam, GtkWidget* canvas) {
    // From WM_NCPOINTERUPDATE to WM_POINTERLEAVE: also hovering above the title bar counts
    if (msg >= WM_NCPOINTERUPDATE && msg <= WM_POINTERLEAVE) {
        POINTER_INFO info{};
        if (GetPointerInfo(GET_POINTERID_WPARAM(wParam), &info) && info.pointerType == PT_PEN) {
            recordPenActivity();
            recordPenTablet(info.sourceDevice, info.dwTime);
            bringMouseToPen(hwnd, msg, info, canvas);
        }
    } else if (msg == WM_DEVICECHANGE) {
        forgetPenDevices();
    }
}

LRESULT CALLBACK menuGuardWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto origProc = reinterpret_cast<WNDPROC>(GetPropW(hwnd, kPropOrigWndProc));
    auto* canvas = reinterpret_cast<GtkWidget*>(GetPropW(hwnd, kPropCanvasWidget));

    if (msg == WM_NCDESTROY) {
        RemovePropW(hwnd, kPropOrigWndProc);
        RemovePropW(hwnd, kPropCanvasWidget);
        if (origProc) {
            SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(origProc));
            return CallWindowProcW(origProc, hwnd, msg, wParam, lParam);
        }
        return DefWindowProcW(hwnd, msg, wParam, lParam);
    }

    trackPen(hwnd, msg, wParam, canvas);
    if (handleDialMessage(hwnd, msg, wParam, lParam)) {
        return 0;
    }

    if (msg == WM_CONTEXTMENU) {
        const int sx = GET_X_LPARAM(lParam);
        const int sy = GET_Y_LPARAM(lParam);
        if (lParam == static_cast<LPARAM>(-1) || isRecentStylusRightButton() || isPenInUse() ||
            isScreenPointOverCanvas(canvas, sx, sy)) {
            return 0;
        }
    } else if (msg == WM_NCRBUTTONDOWN || msg == WM_NCRBUTTONUP || msg == WM_NCRBUTTONDBLCLK) {
        if (isRecentStylusRightButton() || isPenInUse()) {
            return 0;
        }
    } else if (msg == WM_SYSCOMMAND) {
        const UINT cmd = static_cast<UINT>(wParam & 0xFFF0);
        if (cmd == SC_KEYMENU || cmd == SC_MOUSEMENU) {
            POINT pt{};
            const bool havePt = GetCursorPos(&pt) != FALSE;
            if (isRecentStylusRightButton() || (cmd == SC_MOUSEMENU && isPenInUse()) || (havePt && isScreenPointOverCanvas(canvas, pt.x, pt.y)) ||
                (cmd == SC_KEYMENU && lParam == VK_SPACE)) {
                return 0;
            }
        }
    }

    const LRESULT result = origProc ? CallWindowProcW(origProc, hwnd, msg, wParam, lParam) :
                                      DefWindowProcW(hwnd, msg, wParam, lParam);
    endForgottenCapture(hwnd, msg, wParam);
    return result;
}

void installMenuGuard(HWND hwnd) {
    if (GetPropW(hwnd, kPropOrigWndProc)) {
        return;
    }
    auto orig = reinterpret_cast<WNDPROC>(GetWindowLongPtrW(hwnd, GWLP_WNDPROC));
    if (orig && SetPropW(hwnd, kPropOrigWndProc, reinterpret_cast<HANDLE>(orig))) {
        SetWindowLongPtrW(hwnd, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(menuGuardWndProc));
    }
}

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
    if (hwnd && (GetWindowLongPtrW(hwnd, GWL_STYLE) & WS_SYSMENU)) {
        installMenuGuard(hwnd);  // Dialogs have a system menu as well
    }
}

void installGlobalDarkTitlebarHook() {
    static std::atomic<bool> installed{false};
    if (installed.exchange(true)) {
        return;
    }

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
    AllowSetForegroundWindow(ASFW_ANY);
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
    // Brief topmost toggle fallback when Windows foreground-lock prevents SetForegroundWindow
    if (GetForegroundWindow() != hwnd) {
        SetWindowPos(hwnd, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        SetWindowPos(hwnd, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
        BringWindowToTop(hwnd);
        SetForegroundWindow(hwnd);
    }
}

void allowAnyProcessSetForeground() { AllowSetForegroundWindow(ASFW_ANY); }

void installCanvasContextMenuGuard(GtkWidget* mainWindow, GtkWidget* canvasWidget) {
    if (!mainWindow || !GTK_IS_WINDOW(mainWindow)) {
        return;
    }
    auto attach = [mainWindow, canvasWidget]() {
        if (!gtk_widget_get_realized(mainWindow)) {
            return;
        }
        GdkWindow* gdkWin = gtk_widget_get_window(mainWindow);
        if (!gdkWin) {
            return;
        }
        HWND hwnd = reinterpret_cast<HWND>(GDK_WINDOW_HWND(gdkWin));
        if (!hwnd || !IsWindow(hwnd)) {
            return;
        }
        SetPropW(hwnd, kPropCanvasWidget, reinterpret_cast<HANDLE>(canvasWidget));
        installMenuGuard(hwnd);
    };

    if (gtk_widget_get_realized(mainWindow)) {
        attach();
    } else {
        using WidgetPair = std::pair<GtkWidget*, GtkWidget*>;
        g_signal_connect_data(
                mainWindow, "realize",
                G_CALLBACK(+[](GtkWidget*, gpointer data) {
                    auto* fn = static_cast<WidgetPair*>(data);
                    installCanvasContextMenuGuard(fn->first, fn->second);
                }),
                new WidgetPair(mainWindow, canvasWidget),
                [](gpointer d, GClosure*) { delete static_cast<WidgetPair*>(d); },
                GConnectFlags(0));
    }
}

void recordStylusRightButtonActivity() {
    gLastStylusRightBtnTickMs.store(GetTickCount64(), std::memory_order_release);
}

void recordPenActivity() { gLastPenTickMs.store(GetTickCount64(), std::memory_order_release); }

bool isPenInUse() {
    // Set for mouse messages that Windows itself derives from a pen or a finger
    constexpr LPARAM PEN_SIGNATURE = 0xFF515700;
    constexpr LPARAM PEN_SIGNATURE_MASK = 0xFFFFFF00;
    return isRecent(gLastPenTickMs, 1500) || (GetMessageExtraInfo() & PEN_SIGNATURE_MASK) == PEN_SIGNATURE;
}

bool isRightMouseButtonDown() { return GetKeyState(VK_RBUTTON) < 0 || gRepeatedButton != 0; }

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
void allowAnyProcessSetForeground() {}
void installCanvasContextMenuGuard(GtkWidget*, GtkWidget*) {}
void recordStylusRightButtonActivity() {}
void recordPenActivity() {}

bool isPenInUse() { return false; }
bool isRightMouseButtonDown() { return false; }
}  // namespace zournal::win32

#endif
