/*
 * Zournal++
 *
 * The cursors that are painted on the canvas: the circle of the eraser and the box of the highlighter
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <array>

#include <cairo.h>    // for cairo_t
#include <glib.h>     // for gulong
#include <gtk/gtk.h>  // for GtkWidget, GtkAdjustment

#include "util/Color.h"  // for Color

/**
 * A circle that shows exactly what the eraser touches, or a box that is as high as the line of the highlighter. It is painted
 * on top of the pages rather than handed to the system as a cursor image: those are limited in size, not smoothed, and blurry
 * on scaled screens.
 */
class CanvasCursor {
public:
    /// @param canvas The widget to paint on. It is as large as all pages together and scrolled with the adjustments.
    CanvasCursor(GtkWidget* canvas, GtkAdjustment* horizontal, GtkAdjustment* vertical);
    ~CanvasCursor();

    CanvasCursor(const CanvasCursor&) = delete;
    CanvasCursor& operator=(const CanvasCursor&) = delete;

    /// The pointer is at this point of the canvas
    void setPointer(double x, double y);
    /// The pointer is somewhere else
    void pointerLeft();

    /// @param radius In pixels
    void showCircle(double radius, bool pressed);
    /// @param height In pixels
    /// @param ink The color that the highlighter has on the screen
    void showBox(double height, Color ink);
    void hide();

    void paint(cairo_t* cr) const;

    bool isVisible() const { return this->shown && this->hasPointer; }
    bool isBox() const { return this->look.box; }
    double getWidth() const { return this->look.width; }
    double getHeight() const { return this->look.height; }

private:
    struct Look {
        bool box = false;
        double width = 0;
        double height = 0;
        Color ink{};           ///< Box only
        bool pressed = false;  ///< Circle only
        bool operator==(const Look&) const = default;
    };
    void show(const Look& look);
    void queueDraw() const;

private:
    GtkWidget* canvas;
    std::array<GtkAdjustment*, 2> adjustments;
    std::array<gulong, 2> signals{};

    bool hasPointer = false;
    /// Relative to the visible part of the canvas: the pointer stays where it is when the pages are scrolled
    double x = 0;
    double y = 0;
    /// The scroll position that the cursor was last painted for
    std::array<double, 2> scroll{};

    bool shown = false;
    Look look;
};
