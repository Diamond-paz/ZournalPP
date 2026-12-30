/*
 * Zournal++ (Xournal++ fork)
 *
 * Deterministic Stylus Button State Machine, Device Diagnostic Readout, and
 * Customizable Hotkey Profiles (persisted independently in zournal-stylus-profiles.ini).
 */

#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <vector>

#include <gdk/gdk.h>
#include <glib.h>

#include "control/ToolEnums.h"
#include "gui/inputdevices/PenTablet.h"

class Control;

namespace zournal {

enum class StylusTrigger {
    BTN1_TAP = 0,
    BTN1_DOUBLE_TAP,
    BTN1_HOLD,
    BTN2_TAP,
    BTN2_DOUBLE_TAP,
    BTN2_HOLD,
    BTN3_TAP,
    BTN3_HOLD,
    ERASER_TAIL,
    SPACE_BTN1,
    SPACE_BTN2,
    COUNT
};

enum class StylusAction {
    NONE = 0,
    TOGGLE_PEN_ERASER,
    TOGGLE_SELECTION_PREV,
    TEMP_ERASER_HOLD,
    TEMP_SELECTION_HOLD,
    HAND_HOLD,
    HAND_TOGGLE,
    UNDO,
    REDO,
    DRAG_ZOOM,
    TOOL_PEN,
    TOOL_ERASER,
    TOOL_HIGHLIGHTER,
    TOOL_DRAW_SHAPE,
    PREV_PAGE,
    NEXT_PAGE,
    COUNT
};

enum class LogicalStylusButton {
    BTN1 = 0,
    BTN2 = 1,
    BTN3 = 2,
    COUNT = 3
};

struct StylusHotkeyProfile {
    std::string name = "Default";
    std::string deviceMatch;
    std::array<StylusAction, static_cast<size_t>(StylusTrigger::COUNT)> bindings{};

    static StylusHotkeyProfile makeDefault();
};

struct LiveStylusState {
    std::string deviceName = "None detected yet";
    std::string inputSource = "unknown";
    std::string lastEvent = "Waiting for input...";
    std::string activeTool = "Hand";
    uint32_t lastRawButton = 0;
};

struct StylusDownOutcome {
    bool startDragZoom = false;
    bool captured = false;
    bool startImmediateSelection = false;
};

struct StylusMotionOutcome {
    bool startSelectionDrag = false;
    bool startDragZoom = false;
};

struct StylusUpOutcome {
    bool endSelectionDrag = false;
    bool endDragZoom = false;
};

class StylusHotkeyManager {
public:
    explicit StylusHotkeyManager(Control* control);
    ~StylusHotkeyManager();

    StylusHotkeyManager(const StylusHotkeyManager&) = delete;
    StylusHotkeyManager& operator=(const StylusHotkeyManager&) = delete;

    // Labels & enum serialization
    static const char* triggerLabel(StylusTrigger t);
    static const char* triggerKey(StylusTrigger t);
    static const char* actionLabel(StylusAction a);
    static const char* actionKey(StylusAction a);
    static StylusAction actionFromKey(const std::string& key);
    static const char* gdkSourceLabel(GdkInputSource src);
    static std::string toolAndModeLabel(ToolType tool, DrawingType drawingType);

    // Persistence (independent portable-profile/config/xournalpp/zournal-stylus-profiles.ini)
    void load();
    void save() const;

    // Timings (configurable)
    int getHoldMs() const { return holdMs_; }
    int getDoubleTapMs() const { return doubleTapMs_; }
    int getDragPx() const { return dragPx_; }
    bool isDoubleTapEnabled() const { return doubleTapEnabled_; }
    void setTimings(int holdMs, int doubleTapMs, int dragPx);
    void setDoubleTapEnabled(bool enabled);

    // Pressure, separately for each tablet
    PenPressure getPenPressure(const PenTablet& tablet) const;
    void setPenPressure(const PenTablet& tablet, const PenPressure& pressure);

    // Profile CRUD
    const std::vector<StylusHotkeyProfile>& getProfiles() const { return profiles_; }
    std::string getActiveProfileName() const;
    const StylusHotkeyProfile& getActiveProfile() const;
    StylusHotkeyProfile& getActiveProfileMutable();
    bool setActiveProfile(const std::string& name);
    bool createProfile(const std::string& name);
    bool duplicateProfile(const std::string& sourceName, const std::string& newName);
    bool renameProfile(const std::string& oldName, const std::string& newName);
    bool deleteProfile(const std::string& name);
    void resetActiveProfileToDefault();

    StylusAction getAction(StylusTrigger trigger) const;
    void setAction(StylusTrigger trigger, StylusAction action);

    // Live diagnostics & raw capture
    const LiveStylusState& getLiveState() const { return liveState_; }
    void setLiveListener(std::function<void(const LiveStylusState&)> cb);
    void setCaptureCallback(std::function<void(const std::string& desc)> cb);
    bool isCaptureActive() const { return static_cast<bool>(captureCb_); }

    void recordDeviceActivity(const std::string& deviceName, GdkInputSource source);
    void recordRawEvent(uint32_t rawButton, const std::string& classification, const std::string& mods);
    void notifyActiveToolChanged(ToolType tool, DrawingType drawingType);

    /**
     * Deterministic button state machine (Button 1 / Button 2 / Button 3)
     * @param time when the event happened, in ms (0: now). The program may only get to it later.
     */
    StylusDownOutcome onButtonDown(LogicalStylusButton btn, uint32_t rawButton, double x, double y, bool spaceHeld,
                                   const std::string& deviceName, GdkInputSource source, const std::string& mods,
                                   guint32 time = 0);
    StylusMotionOutcome onButtonMotion(LogicalStylusButton btn, double x, double y);
    /// @param used the button has already done something, so this is not a tap
    StylusUpOutcome onButtonUp(LogicalStylusButton btn, guint32 time = 0, bool used = false);
    /**
     * The tip of the pen touches the surface (or a mouse button is pressed) to use the tool. A button that is down is meant
     * to be held then, so its tool is the one to use, however short the button has been down and whatever the pressure is.
     */
    void onTipDown();
    void cancelAllHolds();
    /// Whether a button is down that changes the tool while it is held
    bool isToolButtonDown() const;

    // Direct action executor (also used for hardware eraser tail)
    void executeAction(StylusAction action, bool isRelease = false);

    /**
     * To the selection tool that was chosen last, and from any selection tool back to the tool before. The key S and a tap
     * on Button 2 do the same.
     */
    void toggleSelection();

    /// The selection tool that was chosen last
    ToolType getSelectionMode() const { return selectionMode_; }

    /**
     * Select a tool for as long as something is held, or the tool from before that. It does not count as chosen, so
     * toggleSelection() does not come back to it.
     */
    void selectTemporarily(ToolType tool);

private:
    struct ButtonState {
        bool down = false;
        bool isSecondTap = false;
        bool secondPress = false;  ///< Like isSecondTap, but also after it has become a hold
        bool awaitingSecondTap = false;
        bool holdEngaged = false;
        bool immediateSelectionStarted = false;
        bool selectionDragStarted = false;
        bool chordActive = false;
        bool touched = false;  ///< The tip has touched the surface since then
        guint32 downTime = 0;  ///< Of the event
        gint64 downClock = 0;  ///< When the program got it, in microseconds
        double downX = 0.0;
        double downY = 0.0;
        ToolType holdPrevTool = TOOL_PEN;
        ToolType preTapTool = TOOL_PEN;
        ToolType preTapLastNonSelectTool = TOOL_PEN;
        StylusAction engagedHoldAction = StylusAction::NONE;
        guint holdTimerId = 0;
        guint pendingTapTimerId = 0;
        uint32_t rawButton = 0;
    };

    void clearTimer(guint& id);
    void startHoldTimer(LogicalStylusButton btn, int ms);
    void engageHold(LogicalStylusButton btn, bool fromDrag);
    void restoreFromHold(ButtonState& st);
    /// Whether the button was only tapped, although the time for a hold is over
    bool isLateTap(const ButtonState& st, guint32 upTime) const;
    /// @param before the tool in use, apart from one that is only held
    void toggleSelection(ToolType before);
    void emitLive();
    void ensureDefaultProfileExists();
    static StylusTrigger tapTriggerFor(LogicalStylusButton btn);
    static StylusTrigger doubleTapTriggerFor(LogicalStylusButton btn);
    static StylusTrigger holdTriggerFor(LogicalStylusButton btn);

    Control* control_ = nullptr;
    std::vector<StylusHotkeyProfile> profiles_;
    size_t activeProfileIdx_ = 0;

    int holdMs_ = 200;
    int doubleTapMs_ = 240;
    int dragPx_ = 4;
    bool doubleTapEnabled_ = true;
    std::map<std::string, PenPressure> penPressures_;  ///< By tablet id. Only those that differ from the default

    std::array<ButtonState, static_cast<size_t>(LogicalStylusButton::COUNT)> btnStates_{};
    ToolType lastNonSelectTool_ = TOOL_PEN;
    ToolType toolBeforeHand_ = TOOL_PEN;  ///< For HAND_TOGGLE
    ToolType selectionMode_ = TOOL_SELECT_REGION;
    bool temporaryTool_ = false;

    LiveStylusState liveState_;
    std::function<void(const LiveStylusState&)> liveCb_;
    std::function<void(const std::string&)> captureCb_;
};

}  // namespace zournal
