/*
 * Zournal++ (Xournal++ fork)
 *
 * The dialog for every color that can be chosen: hue, saturation and value directly, without a palette in front of it
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include <gtk/gtk.h>

#include "util/Color.h"
#include "util/HsvColor.h"
#include "util/raii/GtkWindowUPtr.h"

namespace zournal {

class ColorPickerDialog {
public:
    enum Response { RESTORE = 1, SELECT = GTK_RESPONSE_OK, CANCEL = GTK_RESPONSE_CANCEL };

    /// How a color will look. A circle has two parts if the theme shows another color than the document has.
    struct Look {
        Color document;
        Color shown;
        std::optional<Color> page;  ///< The page behind it, if it is a color to write with
    };

    struct Options {
        std::string title;
        Color color;                       ///< The one that is chosen at first
        bool hasAlpha = false;             ///< Whether the transparency can be chosen, too
        bool canRestore = false;           ///< With a button for the default color
        std::function<Look(Color)> look{};  ///< If not set, the color looks the same everywhere
        std::vector<std::vector<Color>> swatches{};  ///< Rows of colors to start with
    };

    /// @param answer Called once, before the dialog closes. The color is only meaningful for SELECT.
    ColorPickerDialog(Options options, std::function<void(Response, Color)> answer);
    ~ColorPickerDialog();
    ColorPickerDialog(const ColorPickerDialog&) = delete;
    ColorPickerDialog& operator=(const ColorPickerDialog&) = delete;

    GtkWindow* getWindow() const { return window.get(); }

    Color getColor() const { return color; }
    /// Exactly this color, also if hue, saturation and value are shown rounded
    void setColor(Color c);

private:
    enum Field { HUE, SATURATION, VALUE, ALPHA, FIELD_COUNT };

    GtkWidget* createAreas();
    GtkWidget* createFields();
    GtkWidget* createSwatches();
    GtkWidget* createArea(const char* name, int width, int height, const char* tooltip);

    void setHsv(const HsvColor& value);
    /// @param typing The field that is being edited, which must not change under the cursor
    void update(GtkWidget* typing = nullptr);
    double getField(Field field) const;
    void setField(Field field, double value, GtkWidget* typing);

    void dragTo(GtkWidget* area, double x, double y);
    bool onKey(GtkWidget* area, const GdkEventKey* event);
    void drawPlane(cairo_t* cr) const;
    void drawHue(cairo_t* cr) const;
    void drawPreview(cairo_t* cr) const;
    void giveAnswer(Response response);

private:
    Options options;
    std::function<void(Response, Color)> answer;

    Color color;
    HsvColor hsv;

    xoj::util::GtkWindowUPtr window;
    GtkWidget* plane = nullptr;  ///< Saturation to the right, value upwards
    GtkWidget* hue = nullptr;
    GtkWidget* preview = nullptr;
    GtkWidget* fields[FIELD_COUNT] = {};
    GtkWidget* hex = nullptr;
    bool updating = false;
};

/**
 * Let the color buttons of GTK, such as those of the preferences, open this dialog instead of their own.
 * To be called once, after GTK is initialized.
 */
void useColorPickerForColorButtons();

}  // namespace zournal
