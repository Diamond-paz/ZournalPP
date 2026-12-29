#include "HeldContact.h"

#include <cstdio>   // for snprintf
#include <fstream>  // for ofstream
#include <utility>  // for exchange

#include "filesystem.h"  // for u8path

namespace zournal {

namespace {

InputEvent as(InputEventType type, const InputEvent& event) {
    InputEvent result = event;
    result.type = type;
    result.button = type == MOTION_EVENT ? 0 : 1;
    return result;
}

}  // namespace

std::vector<InputEvent> HeldContact::filter(const InputEvent& event, bool held, std::optional<bool> tabletTip,
                                            bool passGaps) {
    if (event.deviceClass != INPUT_DEVICE_PEN) {
        return {event};
    }
    const bool isTip = event.button == 1 && (event.type == BUTTON_PRESS_EVENT || event.type == BUTTON_RELEASE_EVENT);
    if (isTip) {
        driverTip = event.type == BUTTON_PRESS_EVENT;
    } else if (event.type != MOTION_EVENT) {
        std::vector<InputEvent> result;
        if (event.type == PROXIMITY_OUT_EVENT || event.type == GRAB_BROKEN_EVENT) {
            driverTip = false;
            result = finish();
        }
        result.push_back(event);
        return result;
    }

    if (driverTip || (held && tabletTip.value_or(false))) {
        std::vector<InputEvent> result = std::exchange(withheld, {});
        lost.reset();
        last = event;
        result.push_back(down ? as(MOTION_EVENT, event) : as(BUTTON_PRESS_EVENT, event));
        down = true;
        return result;
    }
    if (!down) {
        return {event};
    }
    if (!held) {
        withheld.clear();
        lost.reset();
        down = false;
        if (event.type == BUTTON_RELEASE_EVENT) {
            return {event};
        }
        return {as(BUTTON_RELEASE_EVENT, last.value_or(event)), event};
    }

    if (!lost) {
        lost = event;
    }
    if (event.timestamp - lost->timestamp >= MAX_GAP) {
        withheld.push_back(as(MOTION_EVENT, event));
        return finish();
    }
    if (passGaps) {
        return {as(MOTION_EVENT, event)};
    }
    withheld.push_back(as(MOTION_EVENT, event));
    return {};
}

std::vector<InputEvent> HeldContact::finish() {
    if (!down || driverTip) {
        return {};
    }
    std::vector<InputEvent> result;
    if (const auto& end = lost ? lost : last) {
        result.push_back(as(BUTTON_RELEASE_EVENT, *end));
    }
    if (!withheld.empty()) {
        result.push_back(withheld.back());  // This is where the pen hovers
    }
    withheld.clear();
    lost.reset();
    down = false;
    return result;
}

void HeldContact::reset() {
    withheld.clear();
    lost.reset();
    down = driverTip;  // The rest of this contact does nothing any more
}

namespace PenTrace {

namespace {
std::ofstream* getFile() {
    static std::ofstream file = [] {
        const char* name = g_getenv("ZOURNAL_PEN_TRACE");
        return name && *name ? std::ofstream(fs::u8path(name), std::ios::app) : std::ofstream();
    }();
    return file.is_open() ? &file : nullptr;
}
}  // namespace

bool isActive() { return getFile() != nullptr; }

void write(const std::string& line) {
    if (auto* file = getFile()) {
        *file << g_get_monotonic_time() / 1000 << ' ' << line << std::endl;
    }
}

void write(const InputEvent& event, bool held, std::optional<bool> tabletTip, const std::vector<InputEvent>& result) {
    if (!isActive() || (event.deviceClass != INPUT_DEVICE_PEN && event.deviceClass != INPUT_DEVICE_MOUSE)) {
        return;
    }
    static constexpr const char* TYPES[] = {"?",     "press", "press2", "press3", "release", "move",
                                            "enter", "leave", "in",     "out",    "scroll",  "broken"};
    char text[160];
    snprintf(text, sizeof(text), "%u %s %s %u at %.1f %.1f pressure %.4f button held %d tablet tip %s ->", event.timestamp,
             event.deviceClass == INPUT_DEVICE_PEN ? "pen" : "mouse", TYPES[event.type], event.button, event.absolute.x,
             event.absolute.y, event.pressure, held, !tabletTip ? "unknown" : *tabletTip ? "1" : "0");
    std::string line = text;
    for (const auto& e: result) {
        line += std::string(" ") + TYPES[e.type];
    }
    write(line);
}

}  // namespace PenTrace

}  // namespace zournal
