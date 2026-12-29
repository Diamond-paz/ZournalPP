#include "DialControl.h"

#include <algorithm>  // for clamp, max
#include <cmath>      // for abs, copysign, exp, log
#include <map>        // for map
#include <vector>     // for vector

#include "control/Control.h"                 // for Control
#include "control/jobs/XournalScheduler.h"   // for XournalScheduler
#include "control/settings/Settings.h"       // for Settings
#include "control/zoom/ZoomControl.h"        // for ZoomControl
#include "gui/Layout.h"                      // for Layout
#include "gui/XournalView.h"                 // for XournalView
#include "gui/inputdevices/InputContext.h"   // for InputContext
#include "gui/scroll/ScrollHandling.h"       // for ScrollHandling
#include "gui/widgets/XournalWidget.h"       // for GTK_XOURNAL
#include "util/Rectangle.h"                  // for Rectangle
#include "util/Util.h"                       // for toWidgetCoords

// Last, because Windows defines macros with the names of some actions
#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <gdk/gdkwin32.h>
#endif

namespace zournal {

namespace {

/// Of each of the two filters. Together the page is this long, twice, behind the dial.
constexpr double GLIDE_SECONDS = 0.055;

/// A full turn has about 24 clicks and zooms by a factor of 3
constexpr double ZOOM_PER_CLICK = 0.05;
constexpr double ZOOM_END = 0.0004;

/// A full slow turn moves the page by about one and a half windows
constexpr double WINDOWS_PER_CLICK = 0.065;
constexpr double MIN_SCROLL_PER_CLICK = 30;  // In pixels
constexpr double SCROLL_END = 0.3;
// Up to three times further if the clicks follow each other quickly
constexpr double SLOW_INTERVAL = 120;  // In ms
constexpr double FAST_INTERVAL = 32;
constexpr double MAX_ACCELERATION = 3;

/// The driver needs up to 3 ms after the report of the tablet
constexpr guint32 MAX_DRIVER_DELAY = 40;

/// A report of the pen says nothing about later than this
constexpr guint32 MAX_TIP_AGE = 50;

}  // namespace

void DialGlide::add(double distance) {
    if (distance * getRest() < 0) {
        target = middle = position;
    }
    target += distance;
}

double DialGlide::advance(double seconds) {
    const double part = 1 - std::exp(-seconds / GLIDE_SECONDS);
    middle += (target - middle) * part;
    const double step = (middle - position) * part;
    position += step;
    return step;
}

DialControl::DialControl(XournalView* view): view(view) {}

DialControl::~DialControl() { stop(); }

bool DialControl::canMove() const {
    if (view->getControl()->getSettings()->isPresentationMode()) {
        return false;
    }
    // The page must not move below a pen that is writing
    const auto* input = GTK_XOURNAL(view->getWidget())->input;
    return !input || !input->isBusy();
}

xoj::util::Point<double> DialControl::getZoomCenter() const {
    const auto visible = view->getLayout()->getVisibleRect();
    GtkWidget* viewport = gtk_widget_get_parent(view->getWidget());
    GtkWidget* window = viewport ? gtk_widget_get_parent(viewport) : view->getWidget();
    GdkSeat* seat = gdk_display_get_default_seat(gtk_widget_get_display(window));
    if (GdkDevice* pointer = seat ? gdk_seat_get_pointer(seat) : nullptr) {
        int x = 0, y = 0;
        gdk_device_get_position(pointer, nullptr, &x, &y);
        const auto pos =
                Util::toWidgetCoords(window, xoj::util::Point{static_cast<double>(x), static_cast<double>(y)});
        if (pos.x >= 0 && pos.y >= 0 && pos.x < visible.width && pos.y < visible.height) {
            return pos;
        }
    }
    return {visible.width / 2, visible.height / 2};
}

void DialControl::zoom(double clicks) {
    ZoomControl* zoom = view->getControl()->getZoomControl();
    if (!canMove() || (!zooming && zoom->isZoomSequenceActive())) {
        return;
    }
    if (!zooming) {
        view->stopSmoothScroll();
        if (zoom->isZoomFitMode()) {
            zoom->setZoomFitMode(false);
        }
        zoom->startZoomSequence(getZoomCenter());
        zooming = true;
    }
    zoomGlide.add(clicks * ZOOM_PER_CLICK);
    start();
}

void DialControl::scroll(double clicks, guint32 time) {
    if (!canMove()) {
        return;
    }
    if (zooming) {
        endZoom();
    }
    const double interval = static_cast<double>(static_cast<guint32>(time - lastScrollTime));
    lastScrollTime = time;
    scrollInterval = interval > 2 * SLOW_INTERVAL ? SLOW_INTERVAL : (scrollInterval + interval) / 2;
    const double speed = std::clamp((SLOW_INTERVAL - scrollInterval) / (SLOW_INTERVAL - FAST_INTERVAL), 0., 1.);
    const double step = std::max(MIN_SCROLL_PER_CLICK, view->getLayout()->getVisibleRect().height * WINDOWS_PER_CLICK);
    scrollGlide.add(clicks * step * (1 + speed * (MAX_ACCELERATION - 1)));
    start();
}

void DialControl::start() {
    if (tickId != 0) {
        return;
    }
    lastTick = g_get_monotonic_time();
    tickId = gtk_widget_add_tick_callback(
            view->getWidget(),
            [](GtkWidget*, GdkFrameClock*, gpointer data) -> gboolean {
                auto* self = static_cast<DialControl*>(data);
                if (self->advance()) {
                    return G_SOURCE_CONTINUE;
                }
                self->tickId = 0;
                self->stop();
                return G_SOURCE_REMOVE;
            },
            this, nullptr);
}

bool DialControl::advance() {
    if (!canMove()) {
        return false;
    }
    const gint64 now = g_get_monotonic_time();
    // If pictures take long, the steps get larger, so that the page does not fall behind the dial
    const double seconds = std::clamp(static_cast<double>(now - lastTick) / 1e6, 0.001, 0.25);
    lastTick = now;

    bool moving = false;
    if (zooming) {
        ZoomControl* zoom = view->getControl()->getZoomControl();
        const double before = zoom->getZoom();
        const double step = zoomGlide.advance(seconds);
        zoom->zoomSequenceChange(before * std::exp(step), false);
        const bool atLimit = zoom->getZoom() == before && std::abs(step) > ZOOM_END;
        if (atLimit || std::abs(zoomGlide.getRest()) < ZOOM_END) {
            endZoom();
        } else {
            moving = true;
        }
    }
    if (std::abs(scrollGlide.getRest()) >= SCROLL_END) {
        GtkAdjustment* vertical = view->getScrollHandling()->getVertical();
        const double before = gtk_adjustment_get_value(vertical);
        const double step = scrollGlide.advance(seconds);
        view->getLayout()->scrollRelative(0, step);
        if (gtk_adjustment_get_value(vertical) == before && std::abs(step) > SCROLL_END) {
            scrollGlide.reset();  // At the end of the document
        } else {
            moving = true;
        }
    }
    return moving;
}

void DialControl::endZoom() {
    zoomGlide.reset();
    if (!zooming) {
        return;
    }
    zooming = false;
    Control* control = view->getControl();
    control->getZoomControl()->endZoomSequence();
    if (auto* scheduler = control->getScheduler()) {
        scheduler->unblockRerenderZoom();  // Draw the pages sharp again right away
    }
}

void DialControl::stop() {
    if (tickId != 0) {
        gtk_widget_remove_tick_callback(view->getWidget(), tickId);
        tickId = 0;
    }
    endZoom();
    scrollGlide.reset();
}

std::optional<bool> TabletTip::read(const std::uint8_t* report, std::size_t size) {
    // 08 80 hovering, 81 touching. A held button adds 2 or 4. Then position, pressure and tilt. The dial and keys send Fx, Ex.
    if (size < 8 || report[0] != 0x08 || (report[1] & 0xF0) != 0x80) {
        return std::nullopt;
    }
    return (report[1] & 1) != 0;
}

void TabletTip::record(bool touches, guint32 time) {
    newest = (newest + 1) % reports.size();
    reports[newest] = {time, touches};
}

std::optional<bool> TabletTip::at(guint32 time) const {
    for (std::size_t i = 0; i < reports.size(); ++i) {
        const auto& report = reports[(newest + reports.size() - i) % reports.size()];
        const auto age = static_cast<gint32>(time - report.time);
        if (report.touches && age >= -1) {
            return age <= static_cast<gint32>(MAX_TIP_AGE) ? report.touches : std::nullopt;
        }
    }
    return std::nullopt;
}

bool DialMessages::isClick(const std::uint8_t* report, std::size_t size) {
    // 08 F1 01 01 00 01: one click to the right, 02 to the left. The button in the middle and the keys send E0.
    return size >= 6 && report[0] == 0x08 && report[1] == 0xF1 && (report[5] == 1 || report[5] == 2);
}

bool DialMessages::isFromDial(guint32 time) const {
    return lastClick && static_cast<guint32>(time - *lastClick) <= MAX_DRIVER_DELAY;
}

std::optional<DialMessages::Command> DialMessages::zoomKey(bool in, guint32 time) const {
    if (!isFromDial(time)) {
        return std::nullopt;
    }
    return Command{Command::ZOOM, in ? 1. : -1.};
}

std::optional<DialMessages::Command> DialMessages::wheel(int delta, guint32 time) const {
    if (!isFromDial(time)) {
        return std::nullopt;
    }
    constexpr double DELTA_PER_CLICK = 120;
    return Command{Command::SCROLL, -delta / DELTA_PER_CLICK};
}

namespace win32 {

#ifdef _WIN32

namespace {

constexpr USHORT USAGE_PAGE_VENDOR = 0xFF00;
constexpr USHORT USAGE_TABLET = 0x01;
constexpr USHORT USAGE_PAGE_GENERIC = 0x01;
constexpr USHORT USAGE_DIAL = 0x0E;  // "System multi-axis controller", as on a Surface Dial
constexpr DWORD VENDOR_HUION = 0x256C;

struct {
    HWND window = nullptr;
    DialControl* control = nullptr;
    DialMessages messages;
    TabletTip tip;
    std::map<HANDLE, bool> isHuion;
    bool registered = false;
    WPARAM swallowedKey = 0;
} dial;

std::optional<RID_DEVICE_INFO_HID> getHidInfo(HANDLE device) {
    RID_DEVICE_INFO info{};
    info.cbSize = sizeof(info);
    UINT size = sizeof(info);
    if (GetRawInputDeviceInfoW(device, RIDI_DEVICEINFO, &info, &size) == static_cast<UINT>(-1) ||
        info.dwType != RIM_TYPEHID) {
        return std::nullopt;
    }
    return info.hid;
}

/// Without such a tablet no reports are needed. A pen sends them all the time.
bool hasTabletWithDial() {
    UINT count = 0;
    if (GetRawInputDeviceList(nullptr, &count, sizeof(RAWINPUTDEVICELIST)) != 0 || count == 0) {
        return false;
    }
    std::vector<RAWINPUTDEVICELIST> devices(count);
    const UINT got = GetRawInputDeviceList(devices.data(), &count, sizeof(RAWINPUTDEVICELIST));
    if (got == static_cast<UINT>(-1)) {
        return false;
    }
    devices.resize(got);
    return std::any_of(devices.begin(), devices.end(), [](const auto& device) {
        const auto hid = device.dwType == RIM_TYPEHID ? getHidInfo(device.hDevice) : std::nullopt;
        return hid && hid->dwVendorId == VENDOR_HUION && hid->usUsagePage == USAGE_PAGE_GENERIC &&
               hid->usUsage == USAGE_DIAL;
    });
}

void updateRegistration() {
    dial.isHuion.clear();
    const bool wanted = hasTabletWithDial();
    if (wanted == dial.registered) {
        return;
    }
    const RAWINPUTDEVICE device{USAGE_PAGE_VENDOR, USAGE_TABLET, wanted ? 0U : static_cast<DWORD>(RIDEV_REMOVE),
                                wanted ? dial.window : nullptr};
    if (RegisterRawInputDevices(&device, 1, sizeof(device))) {
        dial.registered = wanted;
    } else {
        g_warning("The dial of the tablet is not available: error %lu", GetLastError());
    }
}

void readReport(HRAWINPUT handle, guint32 time) {
    alignas(RAWINPUT) BYTE buffer[256];
    UINT size = sizeof(buffer);
    if (GetRawInputData(handle, RID_INPUT, buffer, &size, sizeof(RAWINPUTHEADER)) == static_cast<UINT>(-1)) {
        return;
    }
    const auto* input = reinterpret_cast<const RAWINPUT*>(buffer);
    if (input->header.dwType != RIM_TYPEHID) {
        return;
    }
    const RAWHID& hid = input->data.hid;
    for (DWORD i = 0; i < hid.dwCount; ++i) {
        const BYTE* report = hid.bRawData + i * hid.dwSizeHid;
        const bool click = DialMessages::isClick(report, hid.dwSizeHid);
        const auto tip = TabletTip::read(report, hid.dwSizeHid);
        if (!click && !tip) {
            continue;
        }
        auto [it, isNew] = dial.isHuion.emplace(input->header.hDevice, false);
        if (isNew) {
            const auto info = getHidInfo(input->header.hDevice);
            it->second = info && info->dwVendorId == VENDOR_HUION;
        }
        if (it->second && click) {
            dial.messages.recordClick(time);
        } else if (it->second) {
            dial.tip.record(*tip, time);
        }
    }
}

/// The report should be there first. Do not rely on it.
void readWaitingReports() {
    for (MSG msg; PeekMessageW(&msg, dial.window, WM_INPUT, WM_INPUT, PM_REMOVE);) {
        readReport(reinterpret_cast<HRAWINPUT>(msg.lParam), msg.time);
        DefWindowProcW(msg.hwnd, msg.message, msg.wParam, msg.lParam);
    }
}

bool run(const std::optional<DialMessages::Command>& command, guint32 time) {
    if (!command) {
        return false;
    }
    if (command->kind == DialMessages::Command::ZOOM) {
        dial.control->zoom(command->clicks);
    } else {
        dial.control->scroll(command->clicks, time);
    }
    return true;
}

}  // namespace

void installDial(GtkWidget* mainWindow, DialControl* control) {
    dial.control = control;
    if (!control) {
        return;
    }
    auto attach = +[](GtkWidget* window, gpointer) {
        dial.window = reinterpret_cast<HWND>(GDK_WINDOW_HWND(gtk_widget_get_window(window)));
        updateRegistration();
    };
    if (gtk_widget_get_realized(mainWindow)) {
        attach(mainWindow, nullptr);
    } else {
        g_signal_connect_after(mainWindow, "realize", G_CALLBACK(attach), nullptr);
    }
}

std::optional<bool> getTabletTip(guint32 time) {
    if (!dial.registered) {
        return std::nullopt;
    }
    readWaitingReports();
    return dial.tip.at(time);
}

bool handleDialMessage(void* window, unsigned int message, std::uintptr_t wParam, std::intptr_t lParam) {
    if (!dial.control || window != dial.window) {
        return false;
    }
    if (message == WM_INPUT) {
        readReport(reinterpret_cast<HRAWINPUT>(lParam), static_cast<guint32>(GetMessageTime()));
        return false;  // Windows cleans up
    }
    if (message == WM_DEVICECHANGE) {
        updateRegistration();
        return false;
    }
    if (!dial.registered) {
        return false;
    }
    if (message == WM_MOUSEWHEEL) {
        const auto time = static_cast<guint32>(GetMessageTime());
        readWaitingReports();
        const bool plain = (GET_KEYSTATE_WPARAM(wParam) & (MK_CONTROL | MK_SHIFT)) == 0;
        return plain && run(dial.messages.wheel(GET_WHEEL_DELTA_WPARAM(wParam), time), time);
    }
    const bool in = wParam == VK_OEM_PLUS || wParam == VK_ADD;
    const bool out = wParam == VK_OEM_MINUS || wParam == VK_SUBTRACT;
    if (message == WM_KEYDOWN && (in || out) && GetKeyState(VK_CONTROL) < 0) {
        const auto time = static_cast<guint32>(GetMessageTime());
        readWaitingReports();
        if (run(dial.messages.zoomKey(in, time), time)) {
            dial.swallowedKey = wParam;
            return true;
        }
    } else if (message == WM_KEYUP && wParam == dial.swallowedKey && wParam != 0) {
        dial.swallowedKey = 0;
        return true;
    }
    return false;
}

#else

void installDial(GtkWidget*, DialControl*) {}
std::optional<bool> getTabletTip(guint32) { return std::nullopt; }
bool handleDialMessage(void*, unsigned int, std::uintptr_t, std::intptr_t) { return false; }

#endif

}  // namespace win32

}  // namespace zournal
