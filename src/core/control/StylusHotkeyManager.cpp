#include "StylusHotkeyManager.h"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <fstream>
#include <utility>

#include "control/Control.h"
#include "control/ScrollHandler.h"
#include "control/ToolHandler.h"
#include "gui/MainWindow.h"
#include "gui/XournalView.h"
#include "undo/UndoRedoHandler.h"
#include "util/PathUtil.h"
#include "util/StringUtils.h"

namespace zournal {

namespace {

constexpr const char* kConfigFilename = "zournal-stylus-profiles.ini";
constexpr const char* kGlobalGroup = "General";
constexpr const char* kTabletGroupPrefix = "Tablet:";
constexpr std::array<const char*, 3> kPressureModes = {"simple", "curve", "bezier"};  // The order of PenPressure::Mode

// The second press of a double-tap becomes a hold or a drag only after a longer time or distance than a first press, so
// that a slightly slow or shaky double-tap still counts as one
constexpr int SECOND_PRESS_HOLD_FACTOR = 2;
constexpr double SECOND_PRESS_DRAG_PX = 12.0;

// Pressing a button moves the pen a bit. If the lasso already follows the pen, nothing is lost by waiting longer before
// deciding that a short press was not a tap.
constexpr double LASSO_TAP_SLOP_PX = 20.0;

// Holding Button 2 does nothing until the tip touches the surface. If it is released before that, it was a slow tap.
constexpr int SLOW_TAP_MS = 450;

struct TimerPayload {
    StylusHotkeyManager* self;
    LogicalStylusButton btn;
};

}  // namespace

StylusHotkeyProfile StylusHotkeyProfile::makeDefault() {
    StylusHotkeyProfile p;
    p.name = "Default";
    p.bindings.fill(StylusAction::NONE);
    p.bindings[static_cast<size_t>(StylusTrigger::BTN1_TAP)] = StylusAction::TOGGLE_PEN_ERASER;
    p.bindings[static_cast<size_t>(StylusTrigger::BTN1_DOUBLE_TAP)] = StylusAction::UNDO;
    p.bindings[static_cast<size_t>(StylusTrigger::BTN1_HOLD)] = StylusAction::TEMP_ERASER_HOLD;
    p.bindings[static_cast<size_t>(StylusTrigger::BTN2_TAP)] = StylusAction::TOGGLE_SELECTION_PREV;
    p.bindings[static_cast<size_t>(StylusTrigger::BTN2_DOUBLE_TAP)] = StylusAction::REDO;
    p.bindings[static_cast<size_t>(StylusTrigger::BTN2_HOLD)] = StylusAction::TEMP_SELECTION_HOLD;
    p.bindings[static_cast<size_t>(StylusTrigger::BTN3_TAP)] = StylusAction::NONE;
    p.bindings[static_cast<size_t>(StylusTrigger::BTN3_HOLD)] = StylusAction::NONE;
    p.bindings[static_cast<size_t>(StylusTrigger::ERASER_TAIL)] = StylusAction::TEMP_ERASER_HOLD;
    p.bindings[static_cast<size_t>(StylusTrigger::SPACE_BTN1)] = StylusAction::DRAG_ZOOM;
    p.bindings[static_cast<size_t>(StylusTrigger::SPACE_BTN2)] = StylusAction::DRAG_ZOOM;
    return p;
}

StylusHotkeyManager::StylusHotkeyManager(Control* control): control_(control) {
    ensureDefaultProfileExists();
    load();
}

StylusHotkeyManager::~StylusHotkeyManager() {
    for (auto& st: btnStates_) {
        clearTimer(st.holdTimerId);
        clearTimer(st.pendingTapTimerId);
    }
}

void StylusHotkeyManager::ensureDefaultProfileExists() {
    if (profiles_.empty()) {
        profiles_.push_back(StylusHotkeyProfile::makeDefault());
        activeProfileIdx_ = 0;
    }
}

const char* StylusHotkeyManager::triggerLabel(StylusTrigger t) {
    switch (t) {
        case StylusTrigger::BTN1_TAP:
            return "Button 1 — Tap";
        case StylusTrigger::BTN1_DOUBLE_TAP:
            return "Button 1 — Double-Tap";
        case StylusTrigger::BTN1_HOLD:
            return "Button 1 — Hold";
        case StylusTrigger::BTN2_TAP:
            return "Button 2 — Tap";
        case StylusTrigger::BTN2_DOUBLE_TAP:
            return "Button 2 — Double-Tap";
        case StylusTrigger::BTN2_HOLD:
            return "Button 2 — Hold";
        case StylusTrigger::BTN3_TAP:
            return "Button 3 — Tap";
        case StylusTrigger::BTN3_HOLD:
            return "Button 3 — Hold";
        case StylusTrigger::ERASER_TAIL:
            return "Eraser Tail (Hardware)";
        case StylusTrigger::SPACE_BTN1:
            return "Space or Hand Tool + Button 1";
        case StylusTrigger::SPACE_BTN2:
            return "Space + Button 2";
        default:
            return "Unknown";
    }
}

const char* StylusHotkeyManager::triggerKey(StylusTrigger t) {
    switch (t) {
        case StylusTrigger::BTN1_TAP:
            return "btn1Tap";
        case StylusTrigger::BTN1_DOUBLE_TAP:
            return "btn1DoubleTap";
        case StylusTrigger::BTN1_HOLD:
            return "btn1Hold";
        case StylusTrigger::BTN2_TAP:
            return "btn2Tap";
        case StylusTrigger::BTN2_DOUBLE_TAP:
            return "btn2DoubleTap";
        case StylusTrigger::BTN2_HOLD:
            return "btn2Hold";
        case StylusTrigger::BTN3_TAP:
            return "btn3Tap";
        case StylusTrigger::BTN3_HOLD:
            return "btn3Hold";
        case StylusTrigger::ERASER_TAIL:
            return "eraserTail";
        case StylusTrigger::SPACE_BTN1:
            return "spaceBtn1";
        case StylusTrigger::SPACE_BTN2:
            return "spaceBtn2";
        default:
            return "unknown";
    }
}

const char* StylusHotkeyManager::actionLabel(StylusAction a) {
    switch (a) {
        case StylusAction::NONE:
            return "None";
        case StylusAction::TOGGLE_PEN_ERASER:
            return "Toggle Pen ↔ Eraser";
        case StylusAction::TOGGLE_SELECTION_PREV:
            return "Toggle Selection ↔ Previous";
        case StylusAction::TEMP_ERASER_HOLD:
            return "Temporary Eraser (Hold)";
        case StylusAction::TEMP_SELECTION_HOLD:
            return "Select Region (Hold)";
        case StylusAction::HAND_HOLD:
            return "Hand / Pan (Hold)";
        case StylusAction::HAND_TOGGLE:
            return "Hand / Pan (Toggle)";
        case StylusAction::UNDO:
            return "Undo (Ctrl+Z)";
        case StylusAction::REDO:
            return "Redo (Ctrl+Y)";
        case StylusAction::DRAG_ZOOM:
            return "Drag Zoom";
        case StylusAction::TOOL_PEN:
            return "Pen";
        case StylusAction::TOOL_ERASER:
            return "Eraser";
        case StylusAction::TOOL_HIGHLIGHTER:
            return "Highlighter";
        case StylusAction::TOOL_DRAW_SHAPE:
            return "Draw Shape";
        case StylusAction::PREV_PAGE:
            return "Previous Page";
        case StylusAction::NEXT_PAGE:
            return "Next Page";
        default:
            return "None";
    }
}

const char* StylusHotkeyManager::actionKey(StylusAction a) {
    switch (a) {
        case StylusAction::NONE:
            return "none";
        case StylusAction::TOGGLE_PEN_ERASER:
            return "toggle_pen_eraser";
        case StylusAction::TOGGLE_SELECTION_PREV:
            return "toggle_selection_prev";
        case StylusAction::TEMP_ERASER_HOLD:
            return "temp_eraser_hold";
        case StylusAction::TEMP_SELECTION_HOLD:
            return "temp_selection_hold";
        case StylusAction::HAND_HOLD:
            return "hand_hold";
        case StylusAction::HAND_TOGGLE:
            return "hand_toggle";
        case StylusAction::UNDO:
            return "undo";
        case StylusAction::REDO:
            return "redo";
        case StylusAction::DRAG_ZOOM:
            return "drag_zoom";
        case StylusAction::TOOL_PEN:
            return "tool_pen";
        case StylusAction::TOOL_ERASER:
            return "tool_eraser";
        case StylusAction::TOOL_HIGHLIGHTER:
            return "tool_highlighter";
        case StylusAction::TOOL_DRAW_SHAPE:
            return "tool_draw_shape";
        case StylusAction::PREV_PAGE:
            return "prev_page";
        case StylusAction::NEXT_PAGE:
            return "next_page";
        default:
            return "none";
    }
}

StylusAction StylusHotkeyManager::actionFromKey(const std::string& key) {
    for (int i = 0; i < static_cast<int>(StylusAction::COUNT); ++i) {
        auto a = static_cast<StylusAction>(i);
        if (key == actionKey(a)) {
            return a;
        }
    }
    return StylusAction::NONE;
}

const char* StylusHotkeyManager::gdkSourceLabel(GdkInputSource src) {
    switch (src) {
        case GDK_SOURCE_MOUSE:
            return "mouse";
        case GDK_SOURCE_PEN:
            return "pen";
        case GDK_SOURCE_ERASER:
            return "eraser tail";
        case GDK_SOURCE_CURSOR:
            return "cursor";
        case GDK_SOURCE_KEYBOARD:
            return "keyboard";
        case GDK_SOURCE_TOUCHSCREEN:
            return "touchscreen";
        case GDK_SOURCE_TOUCHPAD:
            return "touchpad";
        case GDK_SOURCE_TRACKPOINT:
            return "trackpoint";
        case GDK_SOURCE_TABLET_PAD:
            return "tablet pad";
        default:
            return "unknown";
    }
}

std::string StylusHotkeyManager::toolAndModeLabel(ToolType tool, DrawingType drawingType) {
    std::string base;
    switch (tool) {
        case TOOL_PEN:
            base = "Pen";
            break;
        case TOOL_ERASER:
            base = "Eraser";
            break;
        case TOOL_HIGHLIGHTER:
            base = "Highlighter";
            break;
        case TOOL_HAND:
            base = "Hand";
            break;
        case TOOL_SELECT_REGION:
            base = "Select Region";
            break;
        case TOOL_SELECT_RECT:
            base = "Rect Select";
            break;
        case TOOL_SELECT_OBJECT:
            base = "Object Select";
            break;
        case TOOL_SELECT_PDF_TEXT_LINEAR:
        case TOOL_SELECT_PDF_TEXT_RECT:
            base = "PDF Text Select";
            break;
        case TOOL_TEXT:
            base = "Text";
            break;
        case TOOL_IMAGE:
            base = "Image";
            break;
        case TOOL_VERTICAL_SPACE:
            base = "Vertical Space";
            break;
        default:
            base = "Tool " + std::to_string(static_cast<int>(tool));
            break;
    }
    switch (drawingType) {
        case DRAWING_TYPE_LINE:
            base += " (Line)";
            break;
        case DRAWING_TYPE_RECTANGLE:
            base += " (Rectangle)";
            break;
        case DRAWING_TYPE_ELLIPSE:
            base += " (Ellipse)";
            break;
        case DRAWING_TYPE_ARROW:
            base += " (Arrow)";
            break;
        case DRAWING_TYPE_DOUBLE_ARROW:
            base += " (Double Arrow)";
            break;
        case DRAWING_TYPE_COORDINATE_SYSTEM:
            base += " (Coord System)";
            break;
        case DRAWING_TYPE_SPLINE:
            base += " (Spline)";
            break;
        case DRAWING_TYPE_SHAPE_RECOGNIZER:
            base += " (Shape Recognizer)";
            break;
        default:
            break;
    }
    return base;
}

void StylusHotkeyManager::load() {
    profiles_.clear();
    penPressures_.clear();
    const fs::path path = Util::getConfigFile(kConfigFilename);
    std::error_code ec;
    if (!fs::exists(path, ec) || ec) {
        ensureDefaultProfileExists();
        return;
    }

    GKeyFile* kf = g_key_file_new();
    const std::string pathUtf8(char_cast(path.u8string()));
    if (!g_key_file_load_from_file(kf, pathUtf8.c_str(), G_KEY_FILE_NONE, nullptr)) {
        g_key_file_free(kf);
        ensureDefaultProfileExists();
        return;
    }

    if (g_key_file_has_key(kf, kGlobalGroup, "holdMs", nullptr)) {
        holdMs_ = std::clamp(g_key_file_get_integer(kf, kGlobalGroup, "holdMs", nullptr), 50, 1000);
    }
    if (g_key_file_has_key(kf, kGlobalGroup, "doubleTapMs", nullptr)) {
        doubleTapMs_ = std::clamp(g_key_file_get_integer(kf, kGlobalGroup, "doubleTapMs", nullptr), 80, 600);
    }
    if (g_key_file_has_key(kf, kGlobalGroup, "dragPx", nullptr)) {
        dragPx_ = std::clamp(g_key_file_get_integer(kf, kGlobalGroup, "dragPx", nullptr), 1, 24);
    }
    if (g_key_file_has_key(kf, kGlobalGroup, "doubleTapEnabled", nullptr)) {
        doubleTapEnabled_ = g_key_file_get_boolean(kf, kGlobalGroup, "doubleTapEnabled", nullptr) != FALSE;
    }

    if (gchar* mode = g_key_file_get_string(kf, kGlobalGroup, "selectionMode", nullptr)) {
        if (const ToolType tool = toolTypeFromString(mode); isSelectToolType(tool)) {
            selectionMode_ = tool;
        }
        g_free(mode);
    }

    std::string activeName = "Default";
    if (gchar* an = g_key_file_get_string(kf, kGlobalGroup, "activeProfile", nullptr)) {
        activeName = an;
        g_free(an);
    }

    gsize nGroups = 0;
    gchar** groups = g_key_file_get_groups(kf, &nGroups);
    for (gsize i = 0; i < nGroups; ++i) {
        std::string gName = groups[i];
        if (gName.rfind(kTabletGroupPrefix, 0) == 0) {
            PenPressure pressure;
            pressure.evenness = std::clamp(g_key_file_get_integer(kf, groups[i], "evenness", nullptr), 0, 100);
            if (g_key_file_has_key(kf, groups[i], "thickness", nullptr)) {
                pressure.thickness = std::clamp(g_key_file_get_integer(kf, groups[i], "thickness", nullptr), 50, 200);
            }
            if (gchar* mode = g_key_file_get_string(kf, groups[i], "mode", nullptr)) {
                for (size_t m = 0; m < kPressureModes.size(); ++m) {
                    if (std::string(mode) == kPressureModes[m]) {
                        pressure.mode = static_cast<PenPressure::Mode>(m);
                    }
                }
                g_free(mode);
            }
            gsize nValues = 0;
            if (gint* values = g_key_file_get_integer_list(kf, groups[i], "curve", &nValues, nullptr)) {
                std::vector<PressurePoint> points;
                for (gsize p = 0; p + 1 < nValues && points.size() < 5; p += 2) {
                    points.push_back({values[p], values[p + 1]});
                }
                pressure.curve = simplifyPressureCurve(points);  // Earlier versions had five points
                g_free(values);
            }
            if (gdouble* values = g_key_file_get_double_list(kf, groups[i], "bezier", &nValues, nullptr)) {
                std::vector<BezierNode> nodes;
                for (gsize v = 0; v + 5 < nValues; v += 6) {
                    nodes.push_back({{values[v], values[v + 1]},
                                     {values[v + 2], values[v + 3]},
                                     {values[v + 4], values[v + 5]}});
                }
                pressure.bezier = BezierPressureCurve(std::move(nodes));
                g_free(values);
            }
            penPressures_[gName.substr(std::string(kTabletGroupPrefix).size())] = pressure;
            continue;
        }
        if (gName.rfind("Profile:", 0) != 0) {
            continue;
        }
        StylusHotkeyProfile prof = StylusHotkeyProfile::makeDefault();
        prof.name = gName.substr(8);
        if (gchar* dm = g_key_file_get_string(kf, groups[i], "deviceMatch", nullptr)) {
            prof.deviceMatch = dm;
            g_free(dm);
        }
        for (int t = 0; t < static_cast<int>(StylusTrigger::COUNT); ++t) {
            auto trig = static_cast<StylusTrigger>(t);
            if (gchar* val = g_key_file_get_string(kf, groups[i], triggerKey(trig), nullptr)) {
                prof.bindings[static_cast<size_t>(t)] = actionFromKey(val);
                g_free(val);
            }
        }
        profiles_.push_back(std::move(prof));
    }
    g_strfreev(groups);
    g_key_file_free(kf);

    ensureDefaultProfileExists();
    setActiveProfile(activeName);
}

void StylusHotkeyManager::save() const {
    const fs::path path = Util::getConfigFile(kConfigFilename);
    GKeyFile* kf = g_key_file_new();

    g_key_file_set_integer(kf, kGlobalGroup, "holdMs", holdMs_);
    g_key_file_set_integer(kf, kGlobalGroup, "doubleTapMs", doubleTapMs_);
    g_key_file_set_integer(kf, kGlobalGroup, "dragPx", dragPx_);
    g_key_file_set_boolean(kf, kGlobalGroup, "doubleTapEnabled", doubleTapEnabled_ ? TRUE : FALSE);
    g_key_file_set_string(kf, kGlobalGroup, "activeProfile", getActiveProfileName().c_str());
    g_key_file_set_string(kf, kGlobalGroup, "selectionMode", std::string(toolTypeToString(selectionMode_)).c_str());

    for (const auto& prof: profiles_) {
        const std::string group = "Profile:" + prof.name;
        g_key_file_set_string(kf, group.c_str(), "deviceMatch", prof.deviceMatch.c_str());
        for (int t = 0; t < static_cast<int>(StylusTrigger::COUNT); ++t) {
            auto trig = static_cast<StylusTrigger>(t);
            g_key_file_set_string(kf, group.c_str(), triggerKey(trig), actionKey(prof.bindings[static_cast<size_t>(t)]));
        }
    }

    for (const auto& [id, pressure]: penPressures_) {
        const std::string group = kTabletGroupPrefix + id;
        g_key_file_set_integer(kf, group.c_str(), "evenness", pressure.evenness);
        g_key_file_set_integer(kf, group.c_str(), "thickness", pressure.thickness);
        g_key_file_set_string(kf, group.c_str(), "mode", kPressureModes[static_cast<size_t>(pressure.mode)]);
        std::vector<gint> values;  // Pen pressure and line width of each point
        for (const auto& point: pressure.curve) {
            values.push_back(point.pen);
            values.push_back(point.line);
        }
        g_key_file_set_integer_list(kf, group.c_str(), "curve", values.data(), values.size());
        std::vector<gdouble> nodes;  // The same for each point and its two handles
        for (const auto& [point, in, out]: pressure.bezier.getNodes()) {
            for (const auto& p: {point, in, out}) {
                nodes.push_back(p.pen);
                nodes.push_back(p.line);
            }
        }
        g_key_file_set_double_list(kf, group.c_str(), "bezier", nodes.data(), nodes.size());
    }

    gsize len = 0;
    gchar* data = g_key_file_to_data(kf, &len, nullptr);
    if (data) {
        std::error_code ec;
        fs::create_directories(path.parent_path(), ec);
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (ofs) {
            ofs.write(data, static_cast<std::streamsize>(len));
        }
        g_free(data);
    }
    g_key_file_free(kf);
}

void StylusHotkeyManager::setTimings(int holdMs, int doubleTapMs, int dragPx) {
    holdMs_ = std::clamp(holdMs, 50, 1000);
    doubleTapMs_ = std::clamp(doubleTapMs, 80, 600);
    dragPx_ = std::clamp(dragPx, 1, 24);
}

void StylusHotkeyManager::setDoubleTapEnabled(bool enabled) {
    doubleTapEnabled_ = enabled;
    if (!enabled) {
        for (auto& st: btnStates_) {
            clearTimer(st.pendingTapTimerId);
            st.awaitingSecondTap = false;
        }
    }
}

PenPressure StylusHotkeyManager::getPenPressure(const PenTablet& tablet) const {
    const auto it = penPressures_.find(tablet.id);
    return it != penPressures_.end() ? it->second : tablet.defaultPressure;
}

void StylusHotkeyManager::setPenPressure(const PenTablet& tablet, const PenPressure& pressure) {
    if (pressure == tablet.defaultPressure) {
        penPressures_.erase(tablet.id);
    } else {
        penPressures_[tablet.id] = pressure;
    }
}

std::string StylusHotkeyManager::getActiveProfileName() const {
    if (profiles_.empty()) {
        return "Default";
    }
    return profiles_[std::min(activeProfileIdx_, profiles_.size() - 1)].name;
}

const StylusHotkeyProfile& StylusHotkeyManager::getActiveProfile() const {
    return profiles_[std::min(activeProfileIdx_, profiles_.size() - 1)];
}

StylusHotkeyProfile& StylusHotkeyManager::getActiveProfileMutable() {
    ensureDefaultProfileExists();
    return profiles_[std::min(activeProfileIdx_, profiles_.size() - 1)];
}

bool StylusHotkeyManager::setActiveProfile(const std::string& name) {
    for (size_t i = 0; i < profiles_.size(); ++i) {
        if (profiles_[i].name == name) {
            activeProfileIdx_ = i;
            return true;
        }
    }
    return false;
}

bool StylusHotkeyManager::createProfile(const std::string& name) {
    if (name.empty()) {
        return false;
    }
    for (const auto& p: profiles_) {
        if (p.name == name) {
            return false;
        }
    }
    StylusHotkeyProfile p = StylusHotkeyProfile::makeDefault();
    p.name = name;
    profiles_.push_back(std::move(p));
    activeProfileIdx_ = profiles_.size() - 1;
    return true;
}

bool StylusHotkeyManager::duplicateProfile(const std::string& sourceName, const std::string& newName) {
    if (newName.empty()) {
        return false;
    }
    for (const auto& p: profiles_) {
        if (p.name == newName) {
            return false;
        }
    }
    for (const auto& p: profiles_) {
        if (p.name == sourceName) {
            StylusHotkeyProfile copy = p;
            copy.name = newName;
            profiles_.push_back(std::move(copy));
            activeProfileIdx_ = profiles_.size() - 1;
            return true;
        }
    }
    return false;
}

bool StylusHotkeyManager::renameProfile(const std::string& oldName, const std::string& newName) {
    if (newName.empty() || oldName == newName) {
        return false;
    }
    for (const auto& p: profiles_) {
        if (p.name == newName) {
            return false;
        }
    }
    for (auto& p: profiles_) {
        if (p.name == oldName) {
            p.name = newName;
            return true;
        }
    }
    return false;
}

bool StylusHotkeyManager::deleteProfile(const std::string& name) {
    if (profiles_.size() <= 1 || name == "Default") {
        return false;
    }
    auto it = std::find_if(profiles_.begin(), profiles_.end(),
                           [&name](const StylusHotkeyProfile& p) { return p.name == name; });
    if (it == profiles_.end()) {
        return false;
    }
    profiles_.erase(it);
    if (activeProfileIdx_ >= profiles_.size()) {
        activeProfileIdx_ = profiles_.size() - 1;
    }
    return true;
}

void StylusHotkeyManager::resetActiveProfileToDefault() {
    auto& active = getActiveProfileMutable();
    const std::string keepName = active.name;
    active = StylusHotkeyProfile::makeDefault();
    active.name = keepName;
}

StylusAction StylusHotkeyManager::getAction(StylusTrigger trigger) const {
    return getActiveProfile().bindings[static_cast<size_t>(trigger)];
}

void StylusHotkeyManager::setAction(StylusTrigger trigger, StylusAction action) {
    getActiveProfileMutable().bindings[static_cast<size_t>(trigger)] = action;
}

void StylusHotkeyManager::setLiveListener(std::function<void(const LiveStylusState&)> cb) {
    liveCb_ = std::move(cb);
    if (liveCb_) {
        liveCb_(liveState_);
    }
}

void StylusHotkeyManager::setCaptureCallback(std::function<void(const std::string& desc)> cb) {
    captureCb_ = std::move(cb);
}

void StylusHotkeyManager::emitLive() {
    if (liveCb_) {
        liveCb_(liveState_);
    }
}

void StylusHotkeyManager::recordDeviceActivity(const std::string& deviceName, GdkInputSource source) {
    bool changed = false;
    bool nameChanged = false;
    if (!deviceName.empty() && liveState_.deviceName != deviceName) {
        liveState_.deviceName = deviceName;
        changed = true;
        nameChanged = true;
    }
    const char* srcStr = gdkSourceLabel(source);
    if (liveState_.inputSource != srcStr) {
        liveState_.inputSource = srcStr;
        changed = true;
    }
    if (nameChanged) {
        bool anyHeld = false;
        for (const auto& st: btnStates_) {
            if (st.down || st.holdEngaged) {
                anyHeld = true;
                break;
            }
        }
        if (!anyHeld) {
            auto toLower = [](std::string s) {
                std::transform(s.begin(), s.end(), s.begin(),
                               [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                return s;
            };
            const std::string devLower = toLower(deviceName);
            for (size_t i = 0; i < profiles_.size(); ++i) {
                if (profiles_[i].deviceMatch.empty()) {
                    continue;
                }
                if (devLower.find(toLower(profiles_[i].deviceMatch)) != std::string::npos) {
                    activeProfileIdx_ = i;
                    break;
                }
            }
        }
    }
    if (changed) {
        emitLive();
    }
}

void StylusHotkeyManager::recordRawEvent(uint32_t rawButton, const std::string& classification,
                                         const std::string& mods) {
    liveState_.lastRawButton = rawButton;
    liveState_.lastEvent = "Button " + std::to_string(rawButton) + " (" + classification + ")" +
                           (mods.empty() ? "" : (" [" + mods + "]"));
    emitLive();
}

void StylusHotkeyManager::notifyActiveToolChanged(ToolType tool, DrawingType drawingType) {
    if (temporaryTool_) {
        // Neither the tool to come back to nor the selection tool that is in use
    } else if (!isSelectToolType(tool)) {
        lastNonSelectTool_ = tool;
    } else if (tool != selectionMode_) {
        selectionMode_ = tool;
        save();
    }
    liveState_.activeTool = toolAndModeLabel(tool, drawingType);
    emitLive();
}

void StylusHotkeyManager::toggleSelection() { toggleSelection(control_->getToolHandler()->getToolType()); }

void StylusHotkeyManager::toggleSelection(ToolType before) {
    if (isSelectToolType(before)) {
        control_->selectTool(lastNonSelectTool_);
    } else {
        lastNonSelectTool_ = before;
        control_->selectTool(selectionMode_);
    }
}

void StylusHotkeyManager::clearTimer(guint& id) {
    if (id != 0) {
        g_source_remove(id);
        id = 0;
    }
}

StylusTrigger StylusHotkeyManager::tapTriggerFor(LogicalStylusButton btn) {
    switch (btn) {
        case LogicalStylusButton::BTN1:
            return StylusTrigger::BTN1_TAP;
        case LogicalStylusButton::BTN2:
            return StylusTrigger::BTN2_TAP;
        default:
            return StylusTrigger::BTN3_TAP;
    }
}

StylusTrigger StylusHotkeyManager::doubleTapTriggerFor(LogicalStylusButton btn) {
    switch (btn) {
        case LogicalStylusButton::BTN1:
            return StylusTrigger::BTN1_DOUBLE_TAP;
        case LogicalStylusButton::BTN2:
            return StylusTrigger::BTN2_DOUBLE_TAP;
        default:
            return StylusTrigger::BTN3_TAP;
    }
}

StylusTrigger StylusHotkeyManager::holdTriggerFor(LogicalStylusButton btn) {
    switch (btn) {
        case LogicalStylusButton::BTN1:
            return StylusTrigger::BTN1_HOLD;
        case LogicalStylusButton::BTN2:
            return StylusTrigger::BTN2_HOLD;
        default:
            return StylusTrigger::BTN3_HOLD;
    }
}

void StylusHotkeyManager::executeAction(StylusAction action, bool isRelease) {
    if (!control_) {
        return;
    }
    ToolHandler* th = control_->getToolHandler();
    if (!th) {
        return;
    }
    const ToolType cur = th->getToolType();

    switch (action) {
        case StylusAction::NONE:
            break;
        case StylusAction::TOGGLE_PEN_ERASER:
            // Eraser and selection tools -> Pen; any other tool -> Eraser
            if (cur == TOOL_ERASER || isSelectToolType(cur) || xoj::tool::isPdfSelectionTool(cur)) {
                control_->selectTool(TOOL_PEN);
            } else {
                control_->selectTool(TOOL_ERASER);
            }
            break;
        case StylusAction::TOGGLE_SELECTION_PREV:
            toggleSelection(cur);
            break;
        case StylusAction::TEMP_ERASER_HOLD:
            if (!isRelease && cur != TOOL_ERASER) {
                selectTemporarily(TOOL_ERASER);
            }
            break;
        case StylusAction::TEMP_SELECTION_HOLD:
            if (!isRelease && cur != TOOL_SELECT_REGION) {
                selectTemporarily(TOOL_SELECT_REGION);
            }
            break;
        case StylusAction::HAND_HOLD:
            if (!isRelease && cur != TOOL_HAND) {
                selectTemporarily(TOOL_HAND);
            }
            break;
        case StylusAction::HAND_TOGGLE:
            if (cur == TOOL_HAND) {
                control_->selectTool(toolBeforeHand_);
            } else {
                toolBeforeHand_ = cur;
                control_->selectTool(TOOL_HAND);
            }
            break;
        case StylusAction::UNDO:
            if (auto* u = control_->getUndoRedoHandler(); u && u->canUndo()) {
                u->undo();
            }
            break;
        case StylusAction::REDO:
            if (auto* u = control_->getUndoRedoHandler(); u && u->canRedo()) {
                u->redo();
            }
            break;
        case StylusAction::DRAG_ZOOM:
            break;
        case StylusAction::TOOL_PEN:
            control_->setToolDrawingType(DRAWING_TYPE_DEFAULT);
            control_->selectTool(TOOL_PEN);
            break;
        case StylusAction::TOOL_ERASER:
            control_->selectTool(TOOL_ERASER);
            break;
        case StylusAction::TOOL_HIGHLIGHTER:
            control_->selectTool(TOOL_HIGHLIGHTER);
            break;
        case StylusAction::TOOL_DRAW_SHAPE:
            control_->selectTool(TOOL_PEN);
            control_->setToolDrawingType(DRAWING_TYPE_RECTANGLE);
            break;
        case StylusAction::PREV_PAGE:
            if (auto* sh = control_->getScrollHandler()) {
                sh->goToPreviousPage();
            }
            break;
        case StylusAction::NEXT_PAGE:
            if (auto* sh = control_->getScrollHandler()) {
                sh->goToNextPage();
            }
            break;
        default:
            break;
    }
}

void StylusHotkeyManager::selectTemporarily(ToolType tool) {
    const bool outer = std::exchange(temporaryTool_, true);
    control_->selectTool(tool);
    temporaryTool_ = outer;
}

void StylusHotkeyManager::startHoldTimer(LogicalStylusButton btn, int ms) {
    auto& st = btnStates_[static_cast<size_t>(btn)];
    auto* payload = new TimerPayload{this, btn};
    st.holdTimerId = g_timeout_add_full(
            G_PRIORITY_DEFAULT, static_cast<guint>(ms),
            [](gpointer data) -> gboolean {
                auto* p = static_cast<TimerPayload*>(data);
                if (p && p->self) {
                    p->self->btnStates_[static_cast<size_t>(p->btn)].holdTimerId = 0;
                    p->self->engageHold(p->btn, false);
                }
                return G_SOURCE_REMOVE;
            },
            payload, [](gpointer data) { delete static_cast<TimerPayload*>(data); });
}

void StylusHotkeyManager::engageHold(LogicalStylusButton btn, bool fromDrag) {
    auto& st = btnStates_[static_cast<size_t>(btn)];
    if (!st.down || st.holdEngaged || st.chordActive) {
        return;
    }
    st.isSecondTap = false;
    clearTimer(st.holdTimerId);
    st.holdEngaged = true;
    const StylusAction holdAct = getAction(holdTriggerFor(btn));
    st.engagedHoldAction = holdAct;
    recordRawEvent(st.rawButton, fromDrag ? "hold-drag" : "hold", "");
    if (st.immediateSelectionStarted && holdAct == StylusAction::TEMP_SELECTION_HOLD) {
        // Already switched to TOOL_SELECT_REGION and started lasso immediately on press
        if (fromDrag) {
            st.selectionDragStarted = true;
        }
        return;
    }
    executeAction(holdAct, false);
}

bool StylusHotkeyManager::isToolButtonDown() const {
    for (auto btn: {LogicalStylusButton::BTN1, LogicalStylusButton::BTN2, LogicalStylusButton::BTN3}) {
        if (!btnStates_[static_cast<size_t>(btn)].down) {
            continue;
        }
        switch (getAction(holdTriggerFor(btn))) {
            case StylusAction::TEMP_ERASER_HOLD:
            case StylusAction::TEMP_SELECTION_HOLD:
            case StylusAction::HAND_HOLD:
                return true;
            default:
                break;
        }
    }
    return false;
}

void StylusHotkeyManager::onTipDown() {
    for (auto btn: {LogicalStylusButton::BTN1, LogicalStylusButton::BTN2, LogicalStylusButton::BTN3}) {
        auto& st = btnStates_[static_cast<size_t>(btn)];
        st.touched = st.down;
        if (st.down && !st.immediateSelectionStarted && getAction(holdTriggerFor(btn)) != StylusAction::NONE) {
            engageHold(btn, true);
        }
    }
}

void StylusHotkeyManager::restoreFromHold(ButtonState& st) {
    const StylusAction act = st.engagedHoldAction;
    const bool hadImmediateSel = st.immediateSelectionStarted;
    st.engagedHoldAction = StylusAction::NONE;
    st.holdEngaged = false;
    st.immediateSelectionStarted = false;
    st.selectionDragStarted = false;
    if (act == StylusAction::TEMP_ERASER_HOLD || act == StylusAction::TEMP_SELECTION_HOLD ||
        act == StylusAction::HAND_HOLD || hadImmediateSel) {
        if (control_ && control_->getToolHandler() && control_->getToolHandler()->getToolType() != st.holdPrevTool) {
            selectTemporarily(st.holdPrevTool);
        }
    }
}

bool StylusHotkeyManager::isLateTap(const ButtonState& st, guint32 upTime) const {
    if (!st.holdEngaged || st.touched || st.selectionDragStarted || st.chordActive) {
        return false;
    }
    int limit = holdMs_ * (st.secondPress ? SECOND_PRESS_HOLD_FACTOR : 1);
    if (st.engagedHoldAction == StylusAction::TEMP_SELECTION_HOLD) {
        limit = std::max(limit, SLOW_TAP_MS);
    }
    // The timer alone says nothing about the button: if the program was busy, the release has been waiting for some time
    const guint32 duration = st.downTime && upTime ?
                                     upTime - st.downTime :
                                     static_cast<guint32>((g_get_monotonic_time() - st.downClock) / 1000);
    return duration < static_cast<guint32>(limit);
}

StylusDownOutcome StylusHotkeyManager::onButtonDown(LogicalStylusButton btn, uint32_t rawButton, double x, double y,
                                                    bool spaceHeld, const std::string& deviceName,
                                                    GdkInputSource source, const std::string& mods, guint32 time) {
    StylusDownOutcome out;
    recordDeviceActivity(deviceName, source);

    if (captureCb_) {
        std::string desc = "Raw button " + std::to_string(rawButton) + " (" + gdkSourceLabel(source) + ") — " +
                           (deviceName.empty() ? "unknown device" : deviceName);
        recordRawEvent(rawButton, "captured", mods);
        auto cb = std::move(captureCb_);
        captureCb_ = nullptr;
        cb(desc);
        out.captured = true;
        return out;
    }

    auto& st = btnStates_[static_cast<size_t>(btn)];
    if (st.down) {
        // Ignore duplicate down events while already held (never overwrite holdPrevTool!)
        return out;
    }

    st.down = true;
    st.touched = false;
    st.secondPress = false;
    st.downTime = time;
    st.downClock = g_get_monotonic_time();
    st.rawButton = rawButton;
    st.downX = x;
    st.downY = y;
    st.holdEngaged = false;
    st.immediateSelectionStarted = false;
    st.selectionDragStarted = false;
    st.chordActive = false;

    // Chord priority: Space + Button 1/2 overrides tap/double-tap/hold
    if (spaceHeld && (btn == LogicalStylusButton::BTN1 || btn == LogicalStylusButton::BTN2)) {
        clearTimer(st.pendingTapTimerId);
        clearTimer(st.holdTimerId);
        st.awaitingSecondTap = false;
        st.chordActive = true;
        const StylusTrigger trig =
                (btn == LogicalStylusButton::BTN1) ? StylusTrigger::SPACE_BTN1 : StylusTrigger::SPACE_BTN2;
        const StylusAction act = getAction(trig);
        recordRawEvent(rawButton, "chord", "Space");
        if (act == StylusAction::DRAG_ZOOM) {
            out.startDragZoom = true;
        } else {
            executeAction(act, false);
        }
        return out;
    }

    // Second tap landed within doubleTapMs while double-tap bindings are enabled:
    // revert the first tap's intermediate toggle and mark Double-Tap (Undo/Redo runs on release).
    if (doubleTapEnabled_ && st.awaitingSecondTap) {
        clearTimer(st.pendingTapTimerId);
        st.awaitingSecondTap = false;
        st.isSecondTap = true;
        st.secondPress = true;
        lastNonSelectTool_ = st.preTapLastNonSelectTool;
        if (control_ && control_->getToolHandler() && control_->getToolHandler()->getToolType() != st.preTapTool) {
            selectTemporarily(st.preTapTool);
        }
        recordRawEvent(rawButton, "double-tap", mods);

        // The press may also turn out to be a hold or a drag that follows a tap quickly
        st.holdPrevTool = st.preTapTool;
        if (getAction(holdTriggerFor(btn)) != StylusAction::NONE) {
            startHoldTimer(btn, holdMs_ * SECOND_PRESS_HOLD_FACTOR);
        }
        return out;
    }

    // Fresh first press: snapshot holdPrevTool and lastNonSelectTool_ ONCE
    st.isSecondTap = false;
    if (control_ && control_->getToolHandler()) {
        st.holdPrevTool = control_->getToolHandler()->getToolType();
    }
    st.preTapLastNonSelectTool = lastNonSelectTool_;
    recordRawEvent(rawButton, "down", mods);

    // Button 2 immediate lasso: switch to Selection and start lasso drag right at press coordinates
    if (btn == LogicalStylusButton::BTN2 && getAction(StylusTrigger::BTN2_HOLD) == StylusAction::TEMP_SELECTION_HOLD) {
        if (control_ && control_->getToolHandler() && control_->getToolHandler()->getToolType() != TOOL_SELECT_REGION) {
            selectTemporarily(TOOL_SELECT_REGION);
        }
        st.immediateSelectionStarted = true;
        out.startImmediateSelection = true;
    }

    startHoldTimer(btn, holdMs_);

    return out;
}

StylusMotionOutcome StylusHotkeyManager::onButtonMotion(LogicalStylusButton btn, double x, double y) {
    StylusMotionOutcome out;
    auto& st = btnStates_[static_cast<size_t>(btn)];
    if (!st.down || st.chordActive) {
        return out;
    }

    const double dist = std::hypot(x - st.downX, y - st.downY);
    if (st.isSecondTap && (dist < std::max(static_cast<double>(dragPx_), SECOND_PRESS_DRAG_PX) ||
                           getAction(holdTriggerFor(btn)) == StylusAction::NONE)) {
        return out;
    }
    if (!st.holdEngaged && st.immediateSelectionStarted &&
        dist < std::max(static_cast<double>(dragPx_), LASSO_TAP_SLOP_PX)) {
        return out;
    }
    if (!st.holdEngaged && dist >= static_cast<double>(dragPx_)) {
        engageHold(btn, true);
        if (st.engagedHoldAction == StylusAction::TEMP_SELECTION_HOLD && !st.selectionDragStarted) {
            st.selectionDragStarted = true;
            out.startSelectionDrag = !st.immediateSelectionStarted;
        } else if (st.engagedHoldAction == StylusAction::DRAG_ZOOM) {
            out.startDragZoom = true;
        }
    } else if (st.holdEngaged && st.engagedHoldAction == StylusAction::TEMP_SELECTION_HOLD &&
               !st.selectionDragStarted && dist >= static_cast<double>(dragPx_)) {
        st.selectionDragStarted = true;
        out.startSelectionDrag = !st.immediateSelectionStarted;
    }
    return out;
}

StylusUpOutcome StylusHotkeyManager::onButtonUp(LogicalStylusButton btn, guint32 time, bool used) {
    StylusUpOutcome out;
    auto& st = btnStates_[static_cast<size_t>(btn)];
    if (!st.down) {
        return out;
    }
    st.down = false;
    clearTimer(st.holdTimerId);

    if (st.chordActive) {
        st.chordActive = false;
        out.endDragZoom = true;
        return out;
    }

    if (!used && isLateTap(st, time)) {
        // Go on as if it had not become a hold
        if (!st.immediateSelectionStarted) {
            restoreFromHold(st);
        }
        st.holdEngaged = false;
        st.engagedHoldAction = StylusAction::NONE;
        st.isSecondTap = st.secondPress;
    }

    if (st.isSecondTap) {
        st.isSecondTap = false;
        if (doubleTapEnabled_ && btn != LogicalStylusButton::BTN3) {
            executeAction(getAction(doubleTapTriggerFor(btn)), false);
        }
        return out;
    }

    if (st.holdEngaged) {
        out.endSelectionDrag = st.selectionDragStarted || st.immediateSelectionStarted;
        out.endDragZoom = (st.engagedHoldAction == StylusAction::DRAG_ZOOM);
        restoreFromHold(st);
        return out;
    }

    // Short tap: execute immediately (0 ms wait!)
    st.preTapTool = st.holdPrevTool;
    const StylusAction tapAct = getAction(tapTriggerFor(btn));

    if (st.immediateSelectionStarted) {
        st.immediateSelectionStarted = false;
        out.endSelectionDrag = true;
        if (tapAct == StylusAction::TOGGLE_SELECTION_PREV) {
            if (control_) {
                toggleSelection(st.holdPrevTool);
            }
        } else {
            if (control_ && control_->getToolHandler() &&
                control_->getToolHandler()->getToolType() != st.holdPrevTool) {
                selectTemporarily(st.holdPrevTool);
            }
            executeAction(tapAct, false);
        }
    } else {
        executeAction(tapAct, false);
    }

    recordRawEvent(st.rawButton, "tap", "");

    // Arm non-blocking double-tap window (only clears awaitingSecondTap on expiry; never delays tool switch)
    if (doubleTapEnabled_ && btn != LogicalStylusButton::BTN3 &&
        getAction(doubleTapTriggerFor(btn)) != StylusAction::NONE) {
        clearTimer(st.pendingTapTimerId);
        st.awaitingSecondTap = true;
        auto* payload = new TimerPayload{this, btn};
        st.pendingTapTimerId = g_timeout_add_full(
                G_PRIORITY_DEFAULT, static_cast<guint>(doubleTapMs_),
                [](gpointer data) -> gboolean {
                    auto* p = static_cast<TimerPayload*>(data);
                    if (p && p->self) {
                        auto& bst = p->self->btnStates_[static_cast<size_t>(p->btn)];
                        bst.awaitingSecondTap = false;
                        bst.pendingTapTimerId = 0;
                    }
                    return G_SOURCE_REMOVE;
                },
                payload, [](gpointer data) { delete static_cast<TimerPayload*>(data); });
    }

    return out;
}

void StylusHotkeyManager::cancelAllHolds() {
    for (auto& st: btnStates_) {
        clearTimer(st.holdTimerId);
        clearTimer(st.pendingTapTimerId);
        if (st.holdEngaged || st.immediateSelectionStarted) {
            restoreFromHold(st);
        }
        st.down = false;
        st.chordActive = false;
        st.holdEngaged = false;
        st.immediateSelectionStarted = false;
        st.selectionDragStarted = false;
        st.awaitingSecondTap = false;
        st.isSecondTap = false;
        st.engagedHoldAction = StylusAction::NONE;
    }
}

}  // namespace zournal
