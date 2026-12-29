/*
 * Zournal++
 *
 * The round cursor of the eraser, painted on the canvas
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <array>

#include <cairo.h>    // for cairo_t
#include <glib.h>     // for gulong
#include <gtk/gtk.h>  // for GtkWidget, GtkAdjustment

/**
 * A circle that shows exactly what the eraser touches. It is painted on top of the pages rather than handed to the
 * system as a cursor image: those are limited in size, not smoothed, and blurry on scaled screens.
 */
class EraserCursor {
public:
    /// @param canvas The widget to paint on. It is as large as all pages together and scrolled with the adjustments.
    EraserCursor(GtkWidget* canvas, GtkAdjustment* horizontal, GtkAdjustment* vertical);
    ~EraserCursor();

    EraserCursor(const EraserCursor&) = delete;
    EraserCursor& operator=(const EraserCursor&) = delete;

    /// The pointer is at this point of the canvas
    void setPointer(double x, double y);
    /// The pointer is somewhere else
    void pointerLeft();

    /// @param radius In pixels
    void show(double radius, bool pressed);
    void hide();

    void paint(cairo_t* cr) const;

    bool isVisible() const { return this->shown && this->hasPointer; }
    double getRadius() const { return this->radius; }

private:
    void queueDraw() const;

private:
    GtkWidget* canvas;
    std::array<GtkAdjustment*, 2> adjustments;
    std::array<gulong, 2> signals{};

    bool hasPointer = false;
    /// Relative to the visible part of the canvas: the pointer stays where it is when the pages are scrolled
    double x = 0;
    double y = 0;
    /// The scroll position that the circle was last painted for
    std::array<double, 2> scroll{};

    bool shown = false;
    bool pressed = false;
    double radius = 0;
};
