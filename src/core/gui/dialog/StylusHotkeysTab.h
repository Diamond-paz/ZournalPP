/*
 * Zournal++ (Xournal++ fork)
 *
 * Preferences -> Stylus & Hotkeys tab: live input readout, raw button capture,
 * custom hotkey profiles, configurable timings, and full trigger/action rebinding.
 */

#pragma once

#include <array>
#include <memory>
#include <string>

#include <gtk/gtk.h>

#include "control/StylusHotkeyManager.h"

#include "BezierCurveEditor.h"
#include "PressureCurveEditor.h"

namespace zournal {

class StylusHotkeysTab {
public:
    explicit StylusHotkeysTab(StylusHotkeyManager* manager);
    ~StylusHotkeysTab();

    GtkWidget* getWidget() const { return rootScrolled_; }
    void save();

private:
    void populateProfilesCombo();
    void loadActiveProfileIntoWidgets();
    void updateLiveReadout(const LiveStylusState& st);
    GtkWidget* createTabletFrame();
    void showTablet(const PenTablet* tablet);
    void showPressureMode(PenPressure::Mode mode);
    void storePenPressure();
    std::string promptText(const char* title, const char* prompt, const std::string& initial);

    StylusHotkeyManager* manager_ = nullptr;
    GtkWidget* rootScrolled_ = nullptr;

    GtkWidget* lblDevice_ = nullptr;
    GtkWidget* lblLastEvent_ = nullptr;
    GtkWidget* lblActiveTool_ = nullptr;
    GtkWidget* btnCapture_ = nullptr;
    GtkWidget* lblCaptureResult_ = nullptr;

    const PenTablet* tablet_ = nullptr;  ///< The tablet whose settings are shown
    GtkWidget* lblTablet_ = nullptr;
    GtkWidget* tabletSettings_ = nullptr;
    GtkWidget* cbPressureMode_ = nullptr;
    GtkWidget* simplePressure_ = nullptr;
    std::unique_ptr<PressureCurveEditor> curveEditor_;
    std::unique_ptr<BezierCurveEditor> bezierEditor_;
    GtkWidget* scEvenness_ = nullptr;
    GtkWidget* scThickness_ = nullptr;
    guint tabletTimer_ = 0;

    GtkWidget* cbProfile_ = nullptr;
    GtkWidget* entryDeviceMatch_ = nullptr;
    GtkWidget* spHoldMs_ = nullptr;
    GtkWidget* spDoubleTapMs_ = nullptr;
    GtkWidget* spDragPx_ = nullptr;
    GtkWidget* chkDoubleTap_ = nullptr;

    std::array<GtkWidget*, static_cast<size_t>(StylusTrigger::COUNT)> actionCombos_{};
    bool updatingUi_ = false;
};

}  // namespace zournal
