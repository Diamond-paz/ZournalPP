#include "StylusHotkeysTab.h"

#include "gui/Win32DarkTitlebar.h"
#include "gui/inputdevices/PenTablet.h"
#include "util/gtk4_helper.h"

namespace zournal {

StylusHotkeysTab::StylusHotkeysTab(StylusHotkeyManager* manager): manager_(manager) {
    rootScrolled_ = gtk_scrolled_window_new(nullptr, nullptr);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(rootScrolled_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);

    GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
    gtk_widget_set_margin_start(vbox, 14);
    gtk_widget_set_margin_end(vbox, 14);
    gtk_widget_set_margin_top(vbox, 12);
    gtk_widget_set_margin_bottom(vbox, 12);
    gtk_container_add(GTK_CONTAINER(rootScrolled_), vbox);

    // 1. Live Stylus & Tool Readout
    GtkWidget* liveFrame = gtk_frame_new("Live Input Device & Tool Readout");
    GtkWidget* liveGrid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(liveGrid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(liveGrid), 12);
    gtk_widget_set_margin_start(liveGrid, 10);
    gtk_widget_set_margin_end(liveGrid, 10);
    gtk_widget_set_margin_top(liveGrid, 8);
    gtk_widget_set_margin_bottom(liveGrid, 8);

    auto addLiveRow = [&](int row, const char* title, GtkWidget*& valLbl) {
        GtkWidget* k = gtk_label_new(title);
        gtk_widget_set_halign(k, GTK_ALIGN_START);
        gtk_style_context_add_class(gtk_widget_get_style_context(k), "dim-label");
        valLbl = gtk_label_new("—");
        gtk_widget_set_halign(valLbl, GTK_ALIGN_START);
        gtk_label_set_selectable(GTK_LABEL(valLbl), TRUE);
        gtk_widget_set_hexpand(valLbl, TRUE);
        gtk_grid_attach(GTK_GRID(liveGrid), k, 0, row, 1, 1);
        gtk_grid_attach(GTK_GRID(liveGrid), valLbl, 1, row, 1, 1);
    };

    addLiveRow(0, "Device / Source:", lblDevice_);
    addLiveRow(1, "Last Event:", lblLastEvent_);
    addLiveRow(2, "Active Tool:", lblActiveTool_);

    GtkWidget* captureRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    btnCapture_ = gtk_toggle_button_new_with_label("Capture Button");
    gtk_widget_set_tooltip_text(btnCapture_, "Click, then press any stylus/mouse button to inspect its raw number");
    lblCaptureResult_ = gtk_label_new("Click 'Capture Button' then press a stylus barrel button.");
    gtk_widget_set_halign(lblCaptureResult_, GTK_ALIGN_START);
    gtk_widget_set_hexpand(lblCaptureResult_, TRUE);
    gtk_box_append(GTK_BOX(captureRow), btnCapture_);
    gtk_box_append(GTK_BOX(captureRow), lblCaptureResult_);
    gtk_grid_attach(GTK_GRID(liveGrid), captureRow, 0, 3, 2, 1);

    gtk_container_add(GTK_CONTAINER(liveFrame), liveGrid);
    gtk_box_append(GTK_BOX(vbox), liveFrame);

    g_signal_connect(btnCapture_, "toggled", G_CALLBACK(+[](GtkToggleButton* tb, gpointer d) {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         if (!self->manager_) {
                             return;
                         }
                         if (gtk_toggle_button_get_active(tb)) {
                             gtk_label_set_text(GTK_LABEL(self->lblCaptureResult_),
                                                "Waiting — press any stylus or mouse button now...");
                             self->manager_->setCaptureCallback([self](const std::string& desc) {
                                 gtk_label_set_text(GTK_LABEL(self->lblCaptureResult_), desc.c_str());
                                 gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(self->btnCapture_), FALSE);
                             });
                         } else {
                             self->manager_->setCaptureCallback({});
                         }
                     }),
                     this);

    // Capture buttons pressed directly on the Preferences tab area while armed
    gtk_widget_add_events(rootScrolled_, GDK_BUTTON_PRESS_MASK);
    g_signal_connect(rootScrolled_, "button-press-event",
                     G_CALLBACK(+[](GtkWidget*, GdkEventButton* ev, gpointer d) -> gboolean {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         if (self->manager_ && self->manager_->isCaptureActive() && ev) {
                             GdkDevice* dev = gdk_event_get_source_device(reinterpret_cast<GdkEvent*>(ev));
                             const std::string dname = dev && gdk_device_get_name(dev) ? gdk_device_get_name(dev) : "";
                             const GdkInputSource src = dev ? gdk_device_get_source(dev) : GDK_SOURCE_MOUSE;
                             std::string desc = "Raw button " + std::to_string(ev->button) + " (" +
                                                StylusHotkeyManager::gdkSourceLabel(src) + ") — " +
                                                (dname.empty() ? "unknown device" : dname);
                             gtk_label_set_text(GTK_LABEL(self->lblCaptureResult_), desc.c_str());
                             self->manager_->recordDeviceActivity(dname, src);
                             self->manager_->recordRawEvent(ev->button, "captured", "");
                             self->manager_->setCaptureCallback({});
                             gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(self->btnCapture_), FALSE);
                             return TRUE;
                         }
                         return FALSE;
                     }),
                     this);

    gtk_box_append(GTK_BOX(vbox), createTabletFrame());

    // 2. Profile / Mode Selector
    GtkWidget* profFrame = gtk_frame_new("Hotkey Profile / Mode");
    GtkWidget* profBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_widget_set_margin_start(profBox, 10);
    gtk_widget_set_margin_end(profBox, 10);
    gtk_widget_set_margin_top(profBox, 8);
    gtk_widget_set_margin_bottom(profBox, 8);

    GtkWidget* profRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
    cbProfile_ = gtk_combo_box_text_new();
    gtk_widget_set_hexpand(cbProfile_, TRUE);
    gtk_box_append(GTK_BOX(profRow), cbProfile_);

    auto mkProfBtn = [&](const char* label, auto onClick) {
        GtkWidget* b = gtk_button_new_with_label(label);
        gtk_box_append(GTK_BOX(profRow), b);
        g_signal_connect_data(
                b, "clicked",
                G_CALLBACK(+[](GtkButton*, gpointer data) { (*static_cast<std::function<void()>*>(data))(); }),
                new std::function<void()>(onClick), [](gpointer d, GClosure*) { delete static_cast<std::function<void()>*>(d); },
                GConnectFlags(0));
    };

    mkProfBtn("New", [this]() {
        const std::string name = promptText("New Profile", "Profile name:", "Custom");
        if (!name.empty() && manager_->createProfile(name)) {
            populateProfilesCombo();
            loadActiveProfileIntoWidgets();
        }
    });
    mkProfBtn("Duplicate", [this]() {
        const std::string cur = manager_->getActiveProfileName();
        const std::string name = promptText("Duplicate Profile", "New profile name:", cur + " Copy");
        if (!name.empty() && manager_->duplicateProfile(cur, name)) {
            populateProfilesCombo();
            loadActiveProfileIntoWidgets();
        }
    });
    mkProfBtn("Rename", [this]() {
        const std::string cur = manager_->getActiveProfileName();
        const std::string name = promptText("Rename Profile", "New name:", cur);
        if (!name.empty() && manager_->renameProfile(cur, name)) {
            populateProfilesCombo();
        }
    });
    mkProfBtn("Delete", [this]() {
        if (manager_->deleteProfile(manager_->getActiveProfileName())) {
            populateProfilesCombo();
            loadActiveProfileIntoWidgets();
        }
    });
    mkProfBtn("Reset Default", [this]() {
        manager_->resetActiveProfileToDefault();
        loadActiveProfileIntoWidgets();
    });
    gtk_box_append(GTK_BOX(profBox), profRow);

    GtkWidget* matchRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_append(GTK_BOX(matchRow), gtk_label_new("Optional GDK device match:"));
    entryDeviceMatch_ = gtk_entry_new();
    gtk_entry_set_placeholder_text(GTK_ENTRY(entryDeviceMatch_), "e.g. Huion / Wacom / Tablet");
    gtk_widget_set_hexpand(entryDeviceMatch_, TRUE);
    gtk_box_append(GTK_BOX(matchRow), entryDeviceMatch_);
    GtkWidget* btnUseCur = gtk_button_new_with_label("Use Current");
    gtk_box_append(GTK_BOX(matchRow), btnUseCur);
    g_signal_connect(btnUseCur, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         const auto& dev = self->manager_->getLiveState().deviceName;
                         if (!dev.empty() && dev != "None detected yet") {
                             gtk_entry_set_text(GTK_ENTRY(self->entryDeviceMatch_), dev.c_str());
                             self->manager_->getActiveProfileMutable().deviceMatch = dev;
                         }
                     }),
                     this);
    gtk_box_append(GTK_BOX(profBox), matchRow);

    gtk_container_add(GTK_CONTAINER(profFrame), profBox);
    gtk_box_append(GTK_BOX(vbox), profFrame);

    g_signal_connect(cbProfile_, "changed", G_CALLBACK(+[](GtkComboBoxText* cb, gpointer d) {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         if (self->updatingUi_) {
                             return;
                         }
                         if (gchar* text = gtk_combo_box_text_get_active_text(cb)) {
                             self->manager_->setActiveProfile(text);
                             g_free(text);
                             self->loadActiveProfileIntoWidgets();
                         }
                     }),
                     this);

    g_signal_connect(entryDeviceMatch_, "changed", G_CALLBACK(+[](GtkEditable* ed, gpointer d) {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         if (self->updatingUi_) {
                             return;
                         }
                         self->manager_->getActiveProfileMutable().deviceMatch = gtk_editable_get_text(ed);
                     }),
                     this);

    // 3. State Machine Timings
    GtkWidget* timingFrame = gtk_frame_new("Tap / Double-Tap / Hold Timings");
    GtkWidget* timingVbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(timingVbox, 10);
    gtk_widget_set_margin_end(timingVbox, 10);
    gtk_widget_set_margin_top(timingVbox, 8);
    gtk_widget_set_margin_bottom(timingVbox, 8);

    GtkWidget* timingRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
    auto addSpin = [&](const char* lbl, int minV, int maxV, int step, GtkWidget*& sp) {
        GtkWidget* b = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 6);
        gtk_box_append(GTK_BOX(b), gtk_label_new(lbl));
        sp = gtk_spin_button_new_with_range(minV, maxV, step);
        gtk_box_append(GTK_BOX(b), sp);
        gtk_box_append(GTK_BOX(timingRow), b);
    };
    addSpin("Hold (ms):", 50, 1000, 10, spHoldMs_);
    addSpin("Double-tap (ms):", 80, 600, 10, spDoubleTapMs_);
    addSpin("Drag threshold (px):", 1, 24, 1, spDragPx_);
    gtk_box_append(GTK_BOX(timingVbox), timingRow);

    chkDoubleTap_ = gtk_check_button_new_with_label("Enable double-tap bindings (Undo / Redo)");
    gtk_widget_set_tooltip_text(
            chkDoubleTap_,
            "Single taps always switch instantly with 0 ms delay. Disable this if you never want double-taps to trigger Undo/Redo.");
    gtk_box_append(GTK_BOX(timingVbox), chkDoubleTap_);
    g_signal_connect(chkDoubleTap_, "toggled", G_CALLBACK(+[](GtkToggleButton* tb, gpointer d) {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         if (!self->updatingUi_ && self->manager_) {
                             self->manager_->setDoubleTapEnabled(gtk_toggle_button_get_active(tb) != FALSE);
                         }
                     }),
                     this);

    gtk_container_add(GTK_CONTAINER(timingFrame), timingVbox);
    gtk_box_append(GTK_BOX(vbox), timingFrame);

    // 4. Trigger -> Action Bindings Table
    GtkWidget* bindFrame = gtk_frame_new("Button & Chord Bindings (Saved to portable-profile/)");
    GtkWidget* bindGrid = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(bindGrid), 6);
    gtk_grid_set_column_spacing(GTK_GRID(bindGrid), 12);
    gtk_widget_set_margin_start(bindGrid, 10);
    gtk_widget_set_margin_end(bindGrid, 10);
    gtk_widget_set_margin_top(bindGrid, 8);
    gtk_widget_set_margin_bottom(bindGrid, 8);

    for (int t = 0; t < static_cast<int>(StylusTrigger::COUNT); ++t) {
        auto trig = static_cast<StylusTrigger>(t);
        GtkWidget* lbl = gtk_label_new(StylusHotkeyManager::triggerLabel(trig));
        gtk_widget_set_halign(lbl, GTK_ALIGN_START);
        gtk_grid_attach(GTK_GRID(bindGrid), lbl, 0, t, 1, 1);

        GtkWidget* combo = gtk_combo_box_text_new();
        gtk_widget_set_hexpand(combo, TRUE);
        for (int a = 0; a < static_cast<int>(StylusAction::COUNT); ++a) {
            gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(combo),
                                           StylusHotkeyManager::actionLabel(static_cast<StylusAction>(a)));
        }
        actionCombos_[static_cast<size_t>(t)] = combo;
        gtk_grid_attach(GTK_GRID(bindGrid), combo, 1, t, 1, 1);

        using TriggerPair = std::pair<StylusHotkeysTab*, StylusTrigger>;
        auto* pair = new TriggerPair(this, trig);
        g_signal_connect_data(
                combo, "changed",
                G_CALLBACK(+[](GtkComboBox* cb, gpointer d) {
                    auto* p = static_cast<TriggerPair*>(d);
                    if (p->first->updatingUi_) {
                        return;
                    }
                    const gint idx = gtk_combo_box_get_active(cb);
                    if (idx >= 0 && idx < static_cast<int>(StylusAction::COUNT)) {
                        p->first->manager_->setAction(p->second, static_cast<StylusAction>(idx));
                    }
                }),
                pair, [](gpointer d, GClosure*) { delete static_cast<TriggerPair*>(d); },
                GConnectFlags(0));
    }

    gtk_container_add(GTK_CONTAINER(bindFrame), bindGrid);
    gtk_box_append(GTK_BOX(vbox), bindFrame);

    populateProfilesCombo();
    loadActiveProfileIntoWidgets();

    if (manager_) {
        manager_->setLiveListener([this](const LiveStylusState& st) { updateLiveReadout(st); });
    }

    gtk_widget_show_all(rootScrolled_);
}

GtkWidget* StylusHotkeysTab::createTabletFrame() {
    GtkWidget* frame = gtk_frame_new("Pen Pressure of This Tablet");
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    gtk_widget_set_margin_start(box, 10);
    gtk_widget_set_margin_end(box, 10);
    gtk_widget_set_margin_top(box, 8);
    gtk_widget_set_margin_bottom(box, 8);

    lblTablet_ = gtk_label_new(nullptr);
    gtk_widget_set_halign(lblTablet_, GTK_ALIGN_START);
    gtk_label_set_xalign(GTK_LABEL(lblTablet_), 0);
    gtk_label_set_line_wrap(GTK_LABEL(lblTablet_), TRUE);
    gtk_box_append(GTK_BOX(box), lblTablet_);

    tabletSettings_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);

    // The order of PenPressure::Mode
    cbPressureMode_ = gtk_combo_box_text_new();
    gtk_widget_set_name(cbPressureMode_, "zournal-pressure-mode");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cbPressureMode_), "Simple (Thickness & Evenness)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cbPressureMode_), "Custom Curve");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cbPressureMode_), "Bézier Curve");
    gtk_widget_set_tooltip_text(cbPressureMode_, "Each tablet has its own mode. The values of all modes are kept.");
    g_signal_connect(cbPressureMode_, "changed", G_CALLBACK(+[](GtkComboBox* cb, gpointer d) {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         self->showPressureMode(static_cast<PenPressure::Mode>(gtk_combo_box_get_active(cb)));
                         self->storePenPressure();
                     }),
                     this);
    GtkWidget* modeRow = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_append(GTK_BOX(modeRow), gtk_label_new("Mode:"));
    gtk_box_append(GTK_BOX(modeRow), cbPressureMode_);
    gtk_box_append(GTK_BOX(tabletSettings_), modeRow);

    simplePressure_ = gtk_grid_new();
    gtk_grid_set_row_spacing(GTK_GRID(simplePressure_), 6);
    gtk_grid_set_column_spacing(GTK_GRID(simplePressure_), 12);
    auto addScale = [this](int row, const char* title, const char* tooltip, int min, int max, int standard) {
        GtkWidget* label = gtk_label_new(title);
        gtk_widget_set_halign(label, GTK_ALIGN_START);
        GtkWidget* scale = gtk_scale_new_with_range(GTK_ORIENTATION_HORIZONTAL, min, max, 5);
        gtk_scale_set_value_pos(GTK_SCALE(scale), GTK_POS_RIGHT);
        gtk_scale_add_mark(GTK_SCALE(scale), standard, GTK_POS_BOTTOM, nullptr);
        gtk_widget_set_hexpand(scale, TRUE);
        gtk_widget_set_tooltip_text(scale, tooltip);
        gtk_grid_attach(GTK_GRID(simplePressure_), label, 0, row, 1, 1);
        gtk_grid_attach(GTK_GRID(simplePressure_), scale, 1, row, 1, 1);
        g_signal_connect(scale, "value-changed", G_CALLBACK(+[](GtkRange*, gpointer d) {
                             static_cast<StylusHotkeysTab*>(d)->storePenPressure();
                         }),
                         this);
        return scale;
    };
    scEvenness_ = addScale(0, "Evenness (%):",
                           "How far differences in pressure are evened out. 0 % uses the pressure as the pen reports it. "
                           "Older pens need more, because they react strongly to small changes and to how the pen is held.",
                           0, 100, 0);
    scThickness_ = addScale(1, "Thickness (%):", "Makes all lines of this pen thicker or thinner", 50, 200, 100);
    gtk_box_append(GTK_BOX(tabletSettings_), simplePressure_);

    curveEditor_ = std::make_unique<PressureCurveEditor>([this](const PressureCurve&) { storePenPressure(); });
    gtk_box_append(GTK_BOX(tabletSettings_), curveEditor_->getWidget());

    bezierEditor_ = std::make_unique<BezierCurveEditor>([this](const BezierPressureCurve&) { storePenPressure(); });
    gtk_box_append(GTK_BOX(tabletSettings_), bezierEditor_->getWidget());

    // Only one of them is visible
    for (GtkWidget* w: {simplePressure_, curveEditor_->getWidget(), bezierEditor_->getWidget()}) {
        gtk_widget_show_all(w);
        gtk_widget_set_no_show_all(w, TRUE);
    }

    GtkWidget* reset = gtk_button_new_with_label("Reset This Tablet");
    gtk_widget_set_tooltip_text(reset, "Restore the standard values of the selected mode. Those of the other modes stay.");
    gtk_widget_set_halign(reset, GTK_ALIGN_START);
    gtk_box_append(GTK_BOX(tabletSettings_), reset);
    g_signal_connect(reset, "clicked", G_CALLBACK(+[](GtkButton*, gpointer d) {
                         auto* self = static_cast<StylusHotkeysTab*>(d);
                         if (self->manager_ && self->tablet_) {
                             PenPressure pressure = self->manager_->getPenPressure(*self->tablet_);
                             const PenPressure& standard = self->tablet_->defaultPressure;
                             switch (pressure.mode) {
                                 case PenPressure::Mode::SIMPLE:
                                     pressure.evenness = standard.evenness;
                                     pressure.thickness = standard.thickness;
                                     break;
                                 case PenPressure::Mode::CURVE:
                                     pressure.curve = standard.curve;
                                     break;
                                 case PenPressure::Mode::BEZIER:
                                     pressure.bezier = standard.bezier;
                                     break;
                             }
                             self->manager_->setPenPressure(*self->tablet_, pressure);
                             self->showTablet(self->tablet_);
                         }
                     }),
                     this);
    gtk_box_append(GTK_BOX(box), tabletSettings_);
    gtk_container_add(GTK_CONTAINER(frame), box);

    showTablet(win32::getLastPenTablet());
    tabletTimer_ = g_timeout_add(
            250,
            [](gpointer d) -> gboolean {
                auto* self = static_cast<StylusHotkeysTab*>(d);
                if (const PenTablet* tablet = win32::getLastPenTablet(); tablet && tablet != self->tablet_) {
                    self->showTablet(tablet);
                }
                return G_SOURCE_CONTINUE;
            },
            this);
    return frame;
}

void StylusHotkeysTab::showTablet(const PenTablet* tablet) {
    tablet_ = tablet;
    gtk_widget_set_sensitive(tabletSettings_, tablet != nullptr);
    gtk_label_set_text(GTK_LABEL(lblTablet_),
                       tablet ? tablet->label.c_str() : "Hold a pen over this window to change the settings of its tablet.");
    const PenPressure pressure = tablet && manager_ ? manager_->getPenPressure(*tablet) : PenPressure{};
    updatingUi_ = true;
    gtk_range_set_value(GTK_RANGE(scEvenness_), pressure.evenness);
    gtk_range_set_value(GTK_RANGE(scThickness_), pressure.thickness);
    curveEditor_->setCurve(pressure.curve);
    bezierEditor_->setCurve(pressure.bezier);
    gtk_combo_box_set_active(GTK_COMBO_BOX(cbPressureMode_), static_cast<int>(pressure.mode));
    updatingUi_ = false;
    showPressureMode(pressure.mode);
}

void StylusHotkeysTab::showPressureMode(PenPressure::Mode mode) {
    gtk_widget_set_visible(simplePressure_, mode == PenPressure::Mode::SIMPLE);
    gtk_widget_set_visible(curveEditor_->getWidget(), mode == PenPressure::Mode::CURVE);
    gtk_widget_set_visible(bezierEditor_->getWidget(), mode == PenPressure::Mode::BEZIER);
}

void StylusHotkeysTab::storePenPressure() {
    if (updatingUi_ || !manager_ || !tablet_) {
        return;
    }
    PenPressure pressure;
    pressure.mode = static_cast<PenPressure::Mode>(gtk_combo_box_get_active(GTK_COMBO_BOX(cbPressureMode_)));
    pressure.curve = curveEditor_->getCurve();
    pressure.bezier = bezierEditor_->getCurve();
    pressure.evenness = static_cast<int>(gtk_range_get_value(GTK_RANGE(scEvenness_)));
    pressure.thickness = static_cast<int>(gtk_range_get_value(GTK_RANGE(scThickness_)));
    manager_->setPenPressure(*tablet_, pressure);
}

StylusHotkeysTab::~StylusHotkeysTab() {
    if (tabletTimer_) {
        g_source_remove(tabletTimer_);
    }
    if (manager_) {
        manager_->setLiveListener({});
        manager_->setCaptureCallback({});
    }
}

void StylusHotkeysTab::populateProfilesCombo() {
    if (!manager_ || !cbProfile_) {
        return;
    }
    updatingUi_ = true;
    gtk_combo_box_text_remove_all(GTK_COMBO_BOX_TEXT(cbProfile_));
    const std::string activeName = manager_->getActiveProfileName();
    int activeIdx = 0;
    const auto& profiles = manager_->getProfiles();
    for (size_t i = 0; i < profiles.size(); ++i) {
        gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(cbProfile_), profiles[i].name.c_str());
        if (profiles[i].name == activeName) {
            activeIdx = static_cast<int>(i);
        }
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(cbProfile_), activeIdx);
    updatingUi_ = false;
}

void StylusHotkeysTab::loadActiveProfileIntoWidgets() {
    if (!manager_) {
        return;
    }
    updatingUi_ = true;
    const auto& prof = manager_->getActiveProfile();
    gtk_entry_set_text(GTK_ENTRY(entryDeviceMatch_), prof.deviceMatch.c_str());
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(spHoldMs_), manager_->getHoldMs());
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(spDoubleTapMs_), manager_->getDoubleTapMs());
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(spDragPx_), manager_->getDragPx());
    if (chkDoubleTap_) {
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(chkDoubleTap_), manager_->isDoubleTapEnabled() ? TRUE : FALSE);
    }
    for (int t = 0; t < static_cast<int>(StylusTrigger::COUNT); ++t) {
        gtk_combo_box_set_active(GTK_COMBO_BOX(actionCombos_[static_cast<size_t>(t)]),
                                 static_cast<gint>(prof.bindings[static_cast<size_t>(t)]));
    }
    updatingUi_ = false;
}

void StylusHotkeysTab::updateLiveReadout(const LiveStylusState& st) {
    if (lblDevice_ && GTK_IS_LABEL(lblDevice_)) {
        const std::string devText = st.deviceName + " (" + st.inputSource + ")";
        gtk_label_set_text(GTK_LABEL(lblDevice_), devText.c_str());
    }
    if (lblLastEvent_ && GTK_IS_LABEL(lblLastEvent_)) {
        gtk_label_set_text(GTK_LABEL(lblLastEvent_), st.lastEvent.c_str());
    }
    if (lblActiveTool_ && GTK_IS_LABEL(lblActiveTool_)) {
        gtk_label_set_text(GTK_LABEL(lblActiveTool_), st.activeTool.c_str());
    }
}

std::string StylusHotkeysTab::promptText(const char* title, const char* prompt, const std::string& initial) {
    GtkWindow* parent = GTK_IS_WINDOW(gtk_widget_get_toplevel(rootScrolled_)) ?
                                GTK_WINDOW(gtk_widget_get_toplevel(rootScrolled_)) :
                                nullptr;
    GtkWidget* dlg = gtk_dialog_new_with_buttons(
            title, parent, static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
            "Cancel", GTK_RESPONSE_CANCEL, "OK", GTK_RESPONSE_ACCEPT, nullptr);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_ACCEPT);
    GtkWidget* area = gtk_dialog_get_content_area(GTK_DIALOG(dlg));
    gtk_container_set_border_width(GTK_CONTAINER(area), 12);
    gtk_box_append(GTK_BOX(area), gtk_label_new(prompt));
    GtkWidget* entry = gtk_entry_new();
    gtk_entry_set_text(GTK_ENTRY(entry), initial.c_str());
    gtk_entry_set_activates_default(GTK_ENTRY(entry), TRUE);
    gtk_box_append(GTK_BOX(area), entry);
    gtk_widget_show_all(dlg);
    zournal::win32::applyDarkTitlebar(dlg);
    std::string out;
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_ACCEPT) {
        out = gtk_entry_get_text(GTK_ENTRY(entry));
    }
    gtk_widget_destroy(dlg);
    return out;
}

void StylusHotkeysTab::save() {
    if (!manager_) {
        return;
    }
    manager_->setTimings(gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(spHoldMs_)),
                         gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(spDoubleTapMs_)),
                         gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(spDragPx_)));
    if (chkDoubleTap_) {
        manager_->setDoubleTapEnabled(gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(chkDoubleTap_)) != FALSE);
    }
    manager_->getActiveProfileMutable().deviceMatch = gtk_entry_get_text(GTK_ENTRY(entryDeviceMatch_));
    manager_->save();
}

}  // namespace zournal
