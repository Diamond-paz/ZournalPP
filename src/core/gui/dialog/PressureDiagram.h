/*
 * Zournal++ (Xournal++ fork)
 *
 * The diagram of pen pressure and line width that the editors for pressure curves have in common
 *
 * It ends at the size of the brush, which is where the standard curves end. Lines may also become thicker than the
 * brush, up to MAX_PRESSURE_CURVE_WIDTH. Few people need that, so the diagram only has room for it on request.
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <optional>
#include <string>

#include <gtk/gtk.h>

#include "util/raii/GObjectSPtr.h"  // for WidgetSPtr

namespace zournal {

class PressureDiagram {
public:
    PressureDiagram(const PressureDiagram&) = delete;
    PressureDiagram& operator=(const PressureDiagram&) = delete;

    GtkWidget* getWidget() const { return box_.get(); }

protected:
    /**
     * @param name Of the drawing area
     * @param hint Shown above it
     */
    PressureDiagram(const char* name, const char* hint);
    virtual ~PressureDiagram();

    /// The curve. Pressure and line width are 1 for 100 %
    virtual double evaluate(double pressure) const = 0;
    virtual void drawPoints(cairo_t* cr) const = 0;
    /// @return Whether the event was used
    virtual bool onPress(const GdkEventButton& event) = 0;
    virtual void onDrag(const GdkEventMotion& event) = 0;
    virtual void onRelease() = 0;
    virtual bool onKey(guint keyval, guint state) = 0;
    /// The diagram got lower: bring everything below getTop()
    virtual void lowerCurve() = 0;

    /// Make room for lines that are thicker than the brush, or remove it
    void setWide(bool wide);
    int getTop() const;
    /// The text below the diagram, with markup
    void showText(const std::string& text);

    /// Position of a value in the drawing area
    double toX(double pen) const;
    double toY(double line) const;
    /// The other way round. May be outside of the diagram
    double toPen(double x) const;
    double toLine(double y) const;

    /// The color of the curve and its points
    static void setCurveColor(cairo_t* cr);
    void setTextColor(cairo_t* cr, double alpha) const;

    xoj::util::WidgetSPtr box_;
    GtkWidget* area_ = nullptr;

private:
    void draw(cairo_t* cr) const;
    bool onPointer(GdkEvent* event);

    GtkWidget* values_ = nullptr;
    GtkWidget* cbWide_ = nullptr;
    bool wide_ = false;
    std::optional<double> pressure_;  ///< Of the pen that touches the area now
};

}  // namespace zournal
