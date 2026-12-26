/*
 * Xournal++
 *
 * [Header description]
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include "PenInputHandler.h"  // for PenInputHandler

class InputContext;
struct InputEvent;

class StylusInputHandler: public PenInputHandler {
public:
    explicit StylusInputHandler(InputContext* inputContext);
    ~StylusInputHandler() override;

    bool handleImpl(InputEvent const& event) override;

    /**
     * @brief Change the tool based on the settings and the Button pressed.
     * In case no button is pressed or the settings for that button are "No Toolchange" this function ensures that the
     * tool selected in the toolbar remains selected.
     *
     * @param event
     * @return true if tool was changed successfully
     * @return false if tool was not changed successfully
     */
    bool changeTool(InputEvent const& event) override;
    void resetTransientState();

private:
    /**
     * How many events since hitting the screen with the stylus are still left to be ignored before actually starting
     * the action. Set according to the user's setting on every button-1-press-event. Will be evaluated and then
     * decreased by one (down to -1) on every button-1-press-event and motion-event. Set to -1 on button-1-release.\n
     * If >0: Ignore the (button-1-press- or motion-) event\n
     * If 0: Start the action (on the next button-1-press- or motion-event)\n
     * If -1: Stylus not touching or action already started, handle the event normally
     */
    int eventsToIgnore = -1;
    guint32 dragZoomButton = 0;
    gint64 stylus1PressTimeUs = 0;
    bool stylus1UsedErasing = false;
    bool stylus1WasAlreadyEraser = false;

    // Stylus Button 2 (button 3) clean Selection tap/hold state (zero stray dot, zero context menu)
    bool stylus2SelectActive = false;
    bool stylus2Dragged = false;
    bool stylus2WasAlreadySelect = false;
    InputEvent stylus2PressEvent{};

    // Plain Ctrl+Left Click SyncTeX reverse search state
    bool syncTexPending = false;
    double syncTexDownAbsX = 0.0;
    double syncTexDownAbsY = 0.0;
    size_t syncTexPdfPage = 0;
    double syncTexPageX = 0.0;
    double syncTexPageY = 0.0;

    void setPressedState(InputEvent const& event);
};
