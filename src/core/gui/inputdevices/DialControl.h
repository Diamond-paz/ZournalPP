/*
 * Zournal++
 *
 * The dial of a drawing tablet: smooth zoom and scrolling
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include <glib.h>     // for guint, gint64
#include <gtk/gtk.h>  // for GtkWidget

#include "util/Point.h"  // for Point

class XournalView;

namespace zournal {

/**
 * Turns the clicks of a dial into a continuous movement. Two low-pass filters in a row: the first one alone would start
 * with a jolt at every click.
 */
class DialGlide {
public:
    /// Go further by this distance. The opposite direction counts from where the movement is, not from where it was going.
    void add(double distance);
    /// @return how far to move in this time
    double advance(double seconds);
    void reset() { *this = DialGlide(); }
    /// The distance that is left
    double getRest() const { return target - position; }

private:
    double target = 0;
    double middle = 0;
    double position = 0;
};

class DialControl {
public:
    explicit DialControl(XournalView* view);
    ~DialControl();
    DialControl(const DialControl&) = delete;
    DialControl& operator=(const DialControl&) = delete;

    /**
     * Zooms like dragging with the middle mouse button: around the pointer, or around the middle of the window if the
     * pointer is somewhere else.
     * @param clicks positive to zoom in
     */
    void zoom(double clicks);

    /**
     * @param clicks positive to scroll down
     * @param time when the dial was turned, in ms. Turning it fast scrolls further.
     */
    void scroll(double clicks, guint32 time);

    /// Ends the movement at once
    void stop();

private:
    bool canMove() const;
    void start();
    bool advance();
    void endZoom();
    xoj::util::Point<double> getZoomCenter() const;

    XournalView* view;
    DialGlide zoomGlide;    ///< Logarithm of the zoom
    DialGlide scrollGlide;  ///< In pixels
    bool zooming = false;
    guint32 lastScrollTime = 0;
    double scrollInterval = 0;  ///< Between two clicks in ms, smoothed
    guint tickId = 0;
    gint64 lastTick = 0;
};

/**
 * What a Huion tablet reports about its pen, some 200 times a second while the pen is near. The driver passes this on a
 * moment later, except for a contact with less than about 3 % of the pressure.
 */
class TabletTip {
public:
    /// @return whether the tip touches the surface, or nothing if this report is not about the pen
    static std::optional<bool> read(const std::uint8_t* report, std::size_t size);

    void record(bool touches, guint32 time);

    /// The state at this time, or nothing if there was no report shortly before
    std::optional<bool> at(guint32 time) const;

private:
    struct Report {
        guint32 time = 0;
        std::optional<bool> touches;
    };
    std::array<Report, 32> reports;  ///< Events can be handled later than the messages they are made of
    std::size_t newest = 0;
};

/**
 * A tablet driver tells programs about the dial by pressing Ctrl and + or - or by turning the mouse wheel, depending on
 * the mode that is chosen with the button in the middle of the dial. The tablet itself reports each click a moment
 * before, which distinguishes the dial from a keyboard and a mouse.
 */
class DialMessages {
public:
    struct Command {
        enum Kind { ZOOM, SCROLL } kind;
        double clicks;
    };

    /// @return whether a report of a Huion tablet says that the dial was turned
    static bool isClick(const std::uint8_t* report, std::size_t size);

    void recordClick(guint32 time) { lastClick = time; }

    /// Ctrl and + or - was pressed. Returns nothing if this was not the dial.
    std::optional<Command> zoomKey(bool in, guint32 time) const;
    /// The mouse wheel was turned, away from the user if positive
    std::optional<Command> wheel(int delta, guint32 time) const;

private:
    bool isFromDial(guint32 time) const;

    std::optional<guint32> lastClick;
};

namespace win32 {
/// Gives the dial of a tablet to this control while the window is in front
void installDial(GtkWidget* mainWindow, DialControl* control);
/**
 * Whether the tip of the pen touched the surface at that time, as the tablet itself reports it. It does so already at a
 * pressure that its driver still ignores. Only known for tablets with a dial, and only while the window is in front.
 */
std::optional<bool> getTabletTip(guint32 time);
/// @return true if the message comes from the dial and must not reach GTK
bool handleDialMessage(void* window, unsigned int message, std::uintptr_t wParam, std::intptr_t lParam);
}  // namespace win32

}  // namespace zournal
