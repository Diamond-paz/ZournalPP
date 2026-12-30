#include "SelectBackgroundColorDialog.h"

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "control/settings/Settings.h"          // for SElement, Settings
#include "control/themes/PdfThemeRegistry.h"  // for PdfThemeRegistry
#include "util/i18n.h"                        // for _
#include "util/safe_casts.h"                  // for as_unsigned

namespace {
constexpr size_t LAST_COLOR_COUNT = 9;
constexpr const char* SETTINGS_ELEMENT = "lastUsedPageBgColor";

const std::vector<Color> BACKGROUND_COLORS = {
        Colors::xopp_lightpink,       //
        Colors::xopp_bisque,          //
        Colors::xopp_lemonchifon,     //
        Colors::xopp_palegoldenrod,   //
        Colors::xopp_lavender,        //
        Colors::xopp_gainsboro03,     //
        Colors::xopp_antiquewhite,    //
        Colors::xopp_gainsboro,       //
        Colors::xopp_snow             //
};

const std::vector<Color> XOURNAL_COLORS = {
        Colors::white,             //
        Colors::xopp_paleturqoise,  //
        Colors::xopp_aquamarine,    //
        Colors::xopp_pink,          //
        Colors::xopp_lightsalmon,   //
        Colors::xopp_khaki          //
};

std::string settingName(size_t i) {
    char name[16];
    std::snprintf(name, sizeof(name), "color%02u", static_cast<unsigned>(i));
    return name;
}

std::vector<Color> loadLastColors(Settings* settings) {
    std::vector<Color> colors;
    SElement& el = settings->getCustomElement(SETTINGS_ELEMENT);
    int count = 0;
    el.getInt("count", count);
    for (int i = 0; i < count && colors.size() < LAST_COLOR_COUNT; i++) {
        if (int value{}; el.getInt(settingName(static_cast<size_t>(i)), value)) {
            Color c(as_unsigned(value));
            c.alpha = 0xff;
            colors.push_back(c);
        }
    }
    colors.resize(LAST_COLOR_COUNT, Colors::white);
    return colors;
}

void storeLastColor(Settings* settings, Color color) {
    auto colors = loadLastColors(settings);
    if (std::find(colors.begin(), colors.end(), color) != colors.end()) {
        return;  // It is in the list already
    }
    colors.insert(colors.begin(), color);
    colors.resize(LAST_COLOR_COUNT);
    SElement& el = settings->getCustomElement(SETTINGS_ELEMENT);
    el.setInt("count", static_cast<int>(LAST_COLOR_COUNT));
    for (size_t i = 0; i < colors.size(); i++) {
        el.setIntHex(settingName(i), static_cast<int>(uint32_t(colors[i])));
    }
    settings->customSettingsChanged();
}

zournal::ColorPickerDialog::Options getOptions(Settings* settings, Color current) {
    const auto theme = zournal::themes::PdfThemeRegistry::getActiveScreenTheme();
    zournal::ColorPickerDialog::Options options{.title = _("Select background color"), .color = current};
    if (theme.enabled) {
        // The document has one color, and the theme shows another one
        options.look = [theme](Color c) {
            const auto shown = theme.recolor.convertColor({c.red, c.green, c.blue});
            return zournal::ColorPickerDialog::Look{c, Color(shown.red, shown.green, shown.blue), std::nullopt};
        };
    }
    options.swatches = {BACKGROUND_COLORS, XOURNAL_COLORS, loadLastColors(settings)};
    return options;
}
}  // namespace

SelectBackgroundColorDialog::SelectBackgroundColorDialog(Settings* settings, Color current,
                                                         std::function<void(Color)> callback):
        ColorPickerDialog(getOptions(settings, current),
                          [settings, callback = std::move(callback)](Response response, Color color) {
                              if (response == SELECT) {
                                  storeLastColor(settings, color);
                                  callback(color);
                              }
                          }) {}
