#include "Win32ScreenEyedropper.h"

#ifdef _WIN32

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>

namespace zournal::win32 {

namespace {

struct EyedropperState {
    int vx = 0;
    int vy = 0;
    int vw = 0;
    int vh = 0;
    HDC memDC = nullptr;
    HBITMAP dibBmp = nullptr;
    HBITMAP oldBmp = nullptr;
    uint32_t* pixels = nullptr;  // 0x00RRGGBB (top-down BI_RGB 32-bit)
    int curX = 0;
    int curY = 0;
    bool picked = false;
    bool done = false;
    uint8_t pickedR = 0;
    uint8_t pickedG = 0;
    uint8_t pickedB = 0;
};

void samplePixel(const EyedropperState& st, int sx, int sy, uint8_t& r, uint8_t& g, uint8_t& b) {
    if (!st.pixels || st.vw <= 0 || st.vh <= 0) {
        r = g = b = 0;
        return;
    }
    const int cx = std::clamp(sx, 0, st.vw - 1);
    const int cy = std::clamp(sy, 0, st.vh - 1);
    const uint32_t px = st.pixels[static_cast<size_t>(cy) * static_cast<size_t>(st.vw) + static_cast<size_t>(cx)];
    b = static_cast<uint8_t>(px & 0xFF);
    g = static_cast<uint8_t>((px >> 8) & 0xFF);
    r = static_cast<uint8_t>((px >> 16) & 0xFF);
}

void drawLoupeOverlay(HDC hdc, const EyedropperState& st) {
    // Blit frozen desktop screenshot
    BitBlt(hdc, 0, 0, st.vw, st.vh, st.memDC, 0, 0, SRCCOPY);

    const int cx = st.curX;
    const int cy = st.curY;
    uint8_t r = 0, g = 0, b = 0;
    samplePixel(st, cx, cy, r, g, b);

    // Magnified 9x9 pixel loupe (12px per sampled pixel = 108x108 loupe + hex banner)
    constexpr int kGrid = 9;
    constexpr int kHalf = kGrid / 2;
    constexpr int kCell = 12;
    constexpr int kLoupeW = kGrid * kCell;
    constexpr int kLoupeH = kGrid * kCell;
    constexpr int kFooterH = 26;
    constexpr int kBoxW = kLoupeW + 4;
    constexpr int kBoxH = kLoupeH + kFooterH + 6;

    int bx = cx + 22;
    int by = cy + 22;
    if (bx + kBoxW > st.vw - 8) {
        bx = cx - kBoxW - 22;
    }
    if (by + kBoxH > st.vh - 8) {
        by = cy - kBoxH - 22;
    }
    bx = std::clamp(bx, 4, std::max(4, st.vw - kBoxW - 4));
    by = std::clamp(by, 4, std::max(4, st.vh - kBoxH - 4));

    // Dark frame
    HBRUSH frameBg = CreateSolidBrush(RGB(20, 22, 28));
    RECT outer{bx, by, bx + kBoxW, by + kBoxH};
    FillRect(hdc, &outer, frameBg);
    DeleteObject(frameBg);

    HPEN borderPen = CreatePen(PS_SOLID, 2, RGB(88, 166, 255));
    HGDIOBJ oldPen = SelectObject(hdc, borderPen);
    HGDIOBJ oldBrush = SelectObject(hdc, GetStockObject(NULL_BRUSH));
    Rectangle(hdc, bx, by, bx + kBoxW, by + kBoxH);

    // Draw zoomed 9x9 cells
    for (int dy = -kHalf; dy <= kHalf; ++dy) {
        for (int dx = -kHalf; dx <= kHalf; ++dx) {
            uint8_t pr = 0, pg = 0, pb = 0;
            samplePixel(st, cx + dx, cy + dy, pr, pg, pb);
            HBRUSH cellBrush = CreateSolidBrush(RGB(pr, pg, pb));
            RECT cr{bx + 2 + (dx + kHalf) * kCell, by + 2 + (dy + kHalf) * kCell,
                    bx + 2 + (dx + kHalf + 1) * kCell, by + 2 + (dy + kHalf + 1) * kCell};
            FillRect(hdc, &cr, cellBrush);
            DeleteObject(cellBrush);
        }
    }

    // Center pixel target square
    const int lum = (static_cast<int>(r) * 299 + static_cast<int>(g) * 587 + static_cast<int>(b) * 114) / 1000;
    HPEN targetPen = CreatePen(PS_SOLID, 2, lum > 140 ? RGB(0, 0, 0) : RGB(255, 255, 255));
    SelectObject(hdc, targetPen);
    const int tLeft = bx + 2 + kHalf * kCell;
    const int tTop = by + 2 + kHalf * kCell;
    Rectangle(hdc, tLeft, tTop, tLeft + kCell, tTop + kCell);

    // Swatch + #RRGGBB footer
    HBRUSH swBrush = CreateSolidBrush(RGB(r, g, b));
    RECT swRect{bx + 6, by + kLoupeH + 7, bx + 24, by + kLoupeH + 25};
    FillRect(hdc, &swRect, swBrush);
    DeleteObject(swBrush);

    char hexBuf[16];
    std::snprintf(hexBuf, sizeof(hexBuf), "#%02X%02X%02X", r, g, b);
    SetBkMode(hdc, TRANSPARENT);
    SetTextColor(hdc, RGB(240, 244, 250));
    HFONT font = CreateFontA(15, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, ANSI_CHARSET, OUT_DEFAULT_PRECIS,
                             CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, "Consolas");
    HGDIOBJ oldFont = SelectObject(hdc, font);
    RECT txtRect{bx + 30, by + kLoupeH + 6, bx + kBoxW - 4, by + kBoxH - 2};
    DrawTextA(hdc, hexBuf, -1, &txtRect, DT_LEFT | DT_VCENTER | DT_SINGLELINE);

    SelectObject(hdc, oldFont);
    DeleteObject(font);
    SelectObject(hdc, oldPen);
    SelectObject(hdc, oldBrush);
    DeleteObject(targetPen);
    DeleteObject(borderPen);
}

LRESULT CALLBACK eyedropperWndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto* st = reinterpret_cast<EyedropperState*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_SETCURSOR:
            SetCursor(LoadCursorW(nullptr, MAKEINTRESOURCEW(32515)));  // IDC_CROSS
            return TRUE;
        case WM_MOUSEMOVE:
            if (st) {
                st->curX = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                st->curY = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN:
            if (st) {
                st->curX = static_cast<int>(static_cast<short>(LOWORD(lParam)));
                st->curY = static_cast<int>(static_cast<short>(HIWORD(lParam)));
                samplePixel(*st, st->curX, st->curY, st->pickedR, st->pickedG, st->pickedB);
                st->picked = true;
                st->done = true;
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_RBUTTONDOWN:
            if (st) {
                st->picked = false;
                st->done = true;
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && st) {
                st->picked = false;
                st->done = true;
                DestroyWindow(hwnd);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            if (st) {
                // Double-buffer paint to eliminate flicker
                HDC bufDC = CreateCompatibleDC(hdc);
                HBITMAP bufBmp = CreateCompatibleBitmap(hdc, st->vw, st->vh);
                HGDIOBJ oldB = SelectObject(bufDC, bufBmp);
                drawLoupeOverlay(bufDC, *st);
                BitBlt(hdc, 0, 0, st->vw, st->vh, bufDC, 0, 0, SRCCOPY);
                SelectObject(bufDC, oldB);
                DeleteObject(bufBmp);
                DeleteDC(bufDC);
            }
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_DESTROY:
            if (st) {
                st->done = true;
            }
            return 0;
        default:
            return DefWindowProcW(hwnd, msg, wParam, lParam);
    }
}

bool pickColorFromAnyMonitor(GdkRGBA& outRgba) {
    EyedropperState st{};
    st.vx = GetSystemMetrics(SM_XVIRTUALSCREEN);
    st.vy = GetSystemMetrics(SM_YVIRTUALSCREEN);
    st.vw = GetSystemMetrics(SM_CXVIRTUALSCREEN);
    st.vh = GetSystemMetrics(SM_CYVIRTUALSCREEN);
    if (st.vw <= 0 || st.vh <= 0) {
        return false;
    }

    HDC screenDC = GetDC(nullptr);
    if (!screenDC) {
        return false;
    }

    st.memDC = CreateCompatibleDC(screenDC);
    BITMAPINFO bmi{};
    bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bmi.bmiHeader.biWidth = st.vw;
    bmi.bmiHeader.biHeight = -st.vh;  // top-down DIB
    bmi.bmiHeader.biPlanes = 1;
    bmi.bmiHeader.biBitCount = 32;
    bmi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    st.dibBmp = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (!st.dibBmp || !bits) {
        DeleteDC(st.memDC);
        ReleaseDC(nullptr, screenDC);
        return false;
    }
    st.pixels = static_cast<uint32_t*>(bits);
    st.oldBmp = static_cast<HBITMAP>(SelectObject(st.memDC, st.dibBmp));
    BitBlt(st.memDC, 0, 0, st.vw, st.vh, screenDC, st.vx, st.vy, SRCCOPY | CAPTUREBLT);
    ReleaseDC(nullptr, screenDC);

    POINT pt{};
    GetCursorPos(&pt);
    st.curX = pt.x - st.vx;
    st.curY = pt.y - st.vy;

    static const wchar_t* kClassName = L"ZournalScreenEyedropperClass";
    static std::atomic<bool> classRegistered{false};
    HINSTANCE hInst = GetModuleHandleW(nullptr);
    if (!classRegistered.exchange(true)) {
        WNDCLASSW wc{};
        wc.lpfnWndProc = eyedropperWndProc;
        wc.hInstance = hInst;
        wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32515));
        wc.lpszClassName = kClassName;
        RegisterClassW(&wc);
    }

    HWND overlay = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, kClassName, L"", WS_POPUP, st.vx, st.vy, st.vw,
                                   st.vh, nullptr, nullptr, hInst, nullptr);
    if (overlay) {
        SetWindowLongPtrW(overlay, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&st));
        ShowWindow(overlay, SW_SHOW);
        SetForegroundWindow(overlay);
        SetCapture(overlay);

        MSG msg{};
        while (!st.done && GetMessageW(&msg, nullptr, 0, 0) > 0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        ReleaseCapture();
        if (IsWindow(overlay)) {
            DestroyWindow(overlay);
        }
    }

    SelectObject(st.memDC, st.oldBmp);
    DeleteObject(st.dibBmp);
    DeleteDC(st.memDC);

    if (st.picked) {
        outRgba.red = static_cast<double>(st.pickedR) / 255.0;
        outRgba.green = static_cast<double>(st.pickedG) / 255.0;
        outRgba.blue = static_cast<double>(st.pickedB) / 255.0;
        outRgba.alpha = 1.0;
        return true;
    }
    return false;
}

void attachEyedropperToDialog(GtkWidget* dialog) {
    if (!dialog || !GTK_IS_COLOR_CHOOSER_DIALOG(dialog)) {
        return;
    }
    if (g_object_get_data(G_OBJECT(dialog), "zournal-eyedropper-attached") != nullptr) {
        return;
    }
    g_object_set_data(G_OBJECT(dialog), "zournal-eyedropper-attached", GINT_TO_POINTER(1));

    GtkWidget* btn = gtk_button_new_with_label("Eyedropper");
    gtk_widget_set_tooltip_text(btn, "Pick a color from anywhere on any monitor (Esc or Right-Click cancels)");
    GtkWidget* icon = gtk_image_new_from_icon_name("color-select-symbolic", GTK_ICON_SIZE_BUTTON);
    if (icon) {
        gtk_button_set_image(GTK_BUTTON(btn), icon);
        gtk_button_set_always_show_image(GTK_BUTTON(btn), TRUE);
    }

    g_signal_connect(
            btn, "clicked",
            G_CALLBACK(+[](GtkButton*, gpointer data) {
                GtkWidget* dlg = GTK_WIDGET(data);
                if (!dlg || !GTK_IS_COLOR_CHOOSER(dlg)) {
                    return;
                }
                GdkRGBA picked{};
                if (pickColorFromAnyMonitor(picked)) {
                    gtk_color_chooser_set_rgba(GTK_COLOR_CHOOSER(dlg), &picked);
                    // Switch GtkColorChooserDialog into editor view so the exact picked #HEX is visible immediately
                    g_object_set(G_OBJECT(dlg), "show-editor", TRUE, nullptr);
                }
            }),
            dialog);

    gtk_dialog_add_action_widget(GTK_DIALOG(dialog), btn, GTK_RESPONSE_NONE);
    gtk_widget_show_all(btn);
}

gboolean colorDialogRealizeHook(GSignalInvocationHint*, guint, const GValue* paramValues, gpointer) {
    if (!paramValues) {
        return TRUE;
    }
    GObject* obj = static_cast<GObject*>(g_value_get_object(&paramValues[0]));
    if (obj && GTK_IS_COLOR_CHOOSER_DIALOG(obj)) {
        attachEyedropperToDialog(GTK_WIDGET(obj));
    }
    return TRUE;
}

}  // namespace

void installGlobalScreenEyedropperHook() {
    static std::atomic<bool> installed{false};
    if (installed.exchange(true)) {
        return;
    }
    gpointer cls = g_type_class_ref(GTK_TYPE_COLOR_CHOOSER_DIALOG);
    const guint realizeId = g_signal_lookup("realize", GTK_TYPE_WIDGET);
    if (realizeId != 0) {
        g_signal_add_emission_hook(realizeId, 0, colorDialogRealizeHook, nullptr, nullptr);
    }
    g_type_class_unref(cls);
}

}  // namespace zournal::win32

#else

namespace zournal::win32 {
void installGlobalScreenEyedropperHook() {}
}  // namespace zournal::win32

#endif
