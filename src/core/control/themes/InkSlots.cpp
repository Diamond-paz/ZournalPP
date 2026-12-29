#include "InkSlots.h"

#include <algorithm>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

#include "control/settings/Settings.h"
#include "util/i18n.h"

namespace zournal::themes {

namespace {

constexpr const char* SETTINGS_ELEMENT = "zournalInkSlots";

std::string attributeName(size_t slot) { return "slot" + std::to_string(slot + 1); }

/// Colors that count as red, blue or yellow
const std::vector<std::pair<uint32_t, InkSlot>>& knownColors() {
    static const auto list = [] {
        std::vector<std::pair<uint32_t, InkSlot>> v;
        for (uint32_t c: {0xFF0000, 0xED5353, 0xFF5252, 0xE78284, 0xD20F39, 0xED8796, 0xF38BA8, 0xFF5555, 0xE67E80,
                          0xFB4934, 0x9D0006, 0xBF616A, 0xF85149, 0xDC322F, 0xF7768E, 0xB71C1C, 0xB91C1C, 0xEB6F92,
                          0xE03131}) {
            v.emplace_back(c, INK_RED);
        }
        for (uint32_t c: {0x3333CC, 0x002E99, 0x448AFF, 0x8CAAEE, 0x1E66F5, 0x8AADF4, 0x89B4FA, 0x7FBBB3, 0x83A598,
                          0x076678, 0x81A1C1, 0x5E81AC, 0x0277BD, 0x58A6FF, 0x0077B6, 0x268BD2, 0x7AA2F7, 0x31748F,
                          0x1971C2}) {
            v.emplace_back(c, INK_BLUE);
        }
        for (uint32_t c: {0xFFFF00, 0xFFE16B, 0xF8E45C, 0xE5C890, 0xDF8E1D, 0xEED49F, 0xF9E2AF, 0xF1FA8C, 0xDBBC7F,
                          0xFABD2F, 0xB57614, 0xEBCB8B, 0xE3B341, 0xB58900, 0xE0AF68, 0xF9A825, 0xCA8A04, 0xF6C177,
                          0xFFD43B}) {
            v.emplace_back(c, INK_YELLOW);
        }
        std::sort(v.begin(), v.end());
        return v;
    }();
    return list;
}

}  // namespace

const char* getInkSlotName(size_t slot) {
    switch (slot) {
        case INK_RED:
            return C_("Color", "Red");
        case INK_BLUE:
            return C_("Color", "Blue");
        case INK_YELLOW:
            return C_("Color", "Yellow");
        default:
            return C_("Color", "Black");
    }
}

std::optional<InkSlot> findInkSlot(Color c) {
    const auto [minC, maxC] = std::minmax({c.red, c.green, c.blue});
    if (maxC <= 42 && maxC - minC <= 24) {
        return INK_BLACK;  // Black and all inks that are nearly black
    }
    const uint32_t rgb = uint32_t(c) & 0xFFFFFFU;
    const auto& list = knownColors();
    auto it = std::lower_bound(list.begin(), list.end(), rgb, [](const auto& e, uint32_t v) { return e.first < v; });
    return it != list.end() && it->first == rgb ? std::make_optional(it->second) : std::nullopt;
}

InkSlotColors loadInkSlotColors(Settings* settings) {
    auto colors = DEFAULT_INK_SLOT_COLORS;
    SElement& elem = settings->getCustomElement(SETTINGS_ELEMENT);
    for (size_t i = 0; i < colors.size(); ++i) {
        if (int rgb = 0; elem.getInt(attributeName(i), rgb)) {
            colors[i] = Color(static_cast<uint32_t>(rgb) | 0xFF000000U);
        }
    }
    return colors;
}

void saveInkSlotColors(Settings* settings, const InkSlotColors& colors) {
    SElement& elem = settings->getCustomElement(SETTINGS_ELEMENT);
    for (size_t i = 0; i < colors.size(); ++i) {
        elem.setIntHex(attributeName(i), static_cast<int>(uint32_t(colors[i]) & 0xFFFFFFU));
    }
    settings->customSettingsChanged();
}

}  // namespace zournal::themes
