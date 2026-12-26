/*
 * Zournal++ (Xournal++ fork)
 *
 * Preferences -> Stylus & Hotkeys tab: live input readout, raw button capture,
 * custom hotkey profiles, configurable timings, and full trigger/action rebinding.
 */

#pragma once

#include <array>

#include <gtk/gtk.h>

#include "control/StylusHotkeyManager.h"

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
    std::string promptText(const char* title, const char* prompt, const std::string& initial);

    StylusHotkeyManager* manager_ = nullptr;
    GtkWidget* rootScrolled_ = nullptr;

    GtkWidget* lblDevice_ = nullptr;
    GtkWidget* lblLastEvent_ = nullptr;
    GtkWidget* lblActiveTool_ = nullptr;
    GtkWidget* btnCapture_ = nullptr;
    GtkWidget* lblCaptureResult_ = nullptr;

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
