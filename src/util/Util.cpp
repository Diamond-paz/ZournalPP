#include "util/Util.h"

#include <array>         // for array
#include <charconv>      // for from_chars, to_chars
#include <cmath>         // for isfinite
#include <cstdlib>       // for system
#include <cstring>       // for strlen
#include <string>        // for allocator, string
#include <system_error>  // for errc
#include <utility>       // for move
#include <vector>        // for vector

#include <gdk/gdk.h>  // for gdk_cairo_set_source_rgba, gdk_t...

#include "util/Color.h"              // for argb_to_GdkRGBA, rgb_to_GdkRGBA
#include "util/OutputStream.h"       // for OutputStream
#include "util/PlaceholderString.h"  // for PlaceholderString
#include "util/XojMsgBox.h"          // for XojMsgBox
#include "util/i18n.h"               // for FS, _F

#if defined(_MSC_VER)
#include <windows.h>
#else
#include <unistd.h>  // for getpid, pid_t
#endif


void Util::cairo_set_source_rgbi(cairo_t* cr, Color color, double alpha) {
    auto rgba = argb_to_GdkRGBA(color, alpha);
    gdk_cairo_set_source_rgba(cr, &rgba);
}

void Util::cairo_set_source_argb(cairo_t* cr, Color color) {
    auto rgba = argb_to_GdkRGBA(color);
    gdk_cairo_set_source_rgba(cr, &rgba);
}

auto Util::getPid() -> PID {
#if defined(_MSC_VER)
    return GetCurrentProcessId();
#else
    return ::getpid();
#endif
}

auto Util::paintBackgroundWhite(GtkWidget* widget, cairo_t* cr, void*) -> gboolean {
    GtkAllocation alloc;
    gtk_widget_get_allocation(widget, &alloc);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, 0, 0, alloc.width, alloc.height);
    cairo_fill(cr);
    return false;
}

xoj::util::Point<double> Util::toWidgetCoords(GtkWidget* widget, xoj::util::Point<double> absolute_coords) {
    int rx, ry;
    // X11 uses absolute screen coordinates while Wayland uses absolute window coordinates.
    // Converting them to widget-local coordinates will cancel out this difference.
    // `gtk_widget_get_window` doesn't return the actual window, but the local widget-window.
    // GTK4 renames `gdk_window_get_root_coords()` to `gdk_surface_get_root_coords()`
    gdk_window_get_root_coords(gtk_widget_get_window(widget), 0, 0, &rx, &ry);
    return xoj::util::Point<double>{absolute_coords.x - rx, absolute_coords.y - ry};
}

void Util::cairo_set_dash_from_vector(cairo_t* cr, const std::vector<double>& dashes, double offset) {
    cairo_set_dash(cr, dashes.data(), static_cast<int>(dashes.size()), offset);
}

void Util::writeCoordinateString(OutputStream* out, double xVal, double yVal) {
    std::array<char, 2 * NUMBER_BUFFER_SIZE + 1> text;
    char* end = writeNumber(text.data(), xVal);
    *end++ = ' ';
    end = writeNumber(end, yVal);
    out->write(text.data(), static_cast<size_t>(end - text.data()));
}

char* Util::writeNumber(char* buffer, double value) {
    if (std::isfinite(value)) {
        constexpr int PRECISION = 8;  // as in PRECISION_FORMAT_STRING
        const auto [end, error] =
                std::to_chars(buffer, buffer + NUMBER_BUFFER_SIZE, value, std::chars_format::general, PRECISION);
        if (error == std::errc()) {
            return end;
        }
    }
    g_ascii_formatd(buffer, NUMBER_BUFFER_SIZE, PRECISION_FORMAT_STRING, value);
    return buffer + std::strlen(buffer);
}

double Util::readNumber(const char* str, const char* last, const char** end) {
    const char* first = str;
    while (first != last && *first == ' ') {
        ++first;
    }
    double value = 0;
    const auto [stop, error] = std::from_chars(first, last, value);
    if (error == std::errc() && (stop == last || *stop == ' ')) {
        *end = stop;
        return value;
    }
    // Something unusual, such as a plus sign or a number that is too large
    char* parsed = nullptr;
    value = g_ascii_strtod(str, &parsed);
    *end = parsed;
    return value;
}

void Util::systemWithMessage(const char* command) {
    if (auto errc = std::system(command); errc != 0) {
        std::string msg = FS(_F("Error {1} executing system command: {2}") % errc % command);
        XojMsgBox::showErrorToUser(nullptr, msg);
    }
}

bool Util::isFlatpakInstallation() { return fs::exists("/.flatpak-info"); }
