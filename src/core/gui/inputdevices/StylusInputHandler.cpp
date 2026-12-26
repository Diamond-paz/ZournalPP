//
// Created by ulrich on 08.04.19.
//

#include "StylusInputHandler.h"

#include <cmath>  // for abs

#include <glib.h>  // for g_message

#include "control/Control.h"                     // for Control
#include "control/ToolHandler.h"                 // for ToolHandler
#include "control/tools/EditSelection.h"         // for EditSelection
#include "control/settings/Settings.h"           // for Settings
#include "control/settings/SettingsEnums.h"      // for Button, BUTTON_ERASER
#include "gui/PageView.h"                        // for XojPageView
#include "gui/XournalView.h"                     // for XournalView
#include "gui/XournalppCursor.h"                 // for XournalppCursor
#include "gui/inputdevices/HandRecognition.h"    // for HandRecognition
#include "gui/inputdevices/InputEvents.h"        // for InputEvent, BUTTON_P...
#include "gui/inputdevices/PenInputHandler.h"    // for PenInputHandler
#include "gui/inputdevices/PositionInputData.h"  // for PositionInputData
#include "gui/widgets/XournalWidget.h"           // for GtkXournal

#include "InputContext.h"  // for InputContext
#include "InputUtils.h"    // for InputUtils

StylusInputHandler::StylusInputHandler(InputContext* inputContext): PenInputHandler(inputContext) {}

StylusInputHandler::~StylusInputHandler() = default;

auto StylusInputHandler::handleImpl(InputEvent const& event) -> bool {
    // Only handle events when there is no active gesture
    GtkXournal* xournal = inputContext->getXournal();

    // Zournal++ Eyeglass mode / Space+Button 1/2 drag-to-zoom (Space overrides eyeglass!)
    const bool spaceHeld = xournal->view->isSpaceHeld();
    const bool eyeglassActive = xournal->view->isEyeglassModeActive() && !spaceHeld;
    const bool isZoomTriggerPress =
            event.type == BUTTON_PRESS_EVENT &&
            ((event.button == 1 && (eyeglassActive || xournal->view->isSpaceBtnZoomActive())) ||
             (spaceHeld && (event.button == 2 || event.button == 3)));
    if (isZoomTriggerPress) {
        this->dragZoomButton = event.button;
        this->beginDragZoom(event);
        return true;
    }
    if (event.type == MOTION_EVENT && this->dragZoomActive) {
        this->updateDragZoom(event);
        return true;
    }
    if ((event.type == BUTTON_RELEASE_EVENT && this->dragZoomActive && event.button == this->dragZoomButton) ||
        (event.type == GRAB_BROKEN_EVENT && this->dragZoomActive)) {
        this->dragZoomButton = 0;
        this->endDragZoom();
        return true;
    }

    // Zournal++ Stylus Button 2 (button 3) -> Selection (zero stray dot, zero context menu!)
    if (event.type == BUTTON_PRESS_EVENT && event.button == 3 && !spaceHeld) {
        bool hitExistingSelection = false;
        if (xournal->selection) {
            PositionInputData selPos =
                    this->getInputDataRelativeToCurrentPage(xournal->selection->getView(), event);
            hitExistingSelection =
                    xournal->selection->getSelectionTypeForPos(selPos.x, selPos.y, xournal->view->getZoom()) !=
                    CURSOR_SELECTION_NONE;
        }
        if (!hitExistingSelection) {
            auto* ctrl = xournal->view->getControl();
            const ToolType cur = ctrl->getToolHandler()->getToolType();
            this->stylus2SelectActive = true;
            this->stylus2Dragged = false;
            this->stylus2WasAlreadySelect = isSelectToolType(cur);
            this->stylus2PressEvent = event;
            if (!this->stylus2WasAlreadySelect) {
                xournal->view->rememberNonSelectTool(cur);
                ctrl->selectTool(TOOL_SELECT_REGION);
            }
            return true;
        }
    }
    if (this->stylus2SelectActive) {
        if (event.type == MOTION_EVENT) {
            if (!this->stylus2Dragged) {
                if (this->stylus2PressEvent.absolute.distance(event.absolute) >= 4.0) {
                    this->stylus2Dragged = true;
                    this->deviceClassPressed = true;
                    this->modifier3 = true;
                    this->actionStart(this->stylus2PressEvent);
                    this->actionMotion(event);
                }
            } else {
                this->actionMotion(event);
            }
            return true;
        }
        if ((event.type == BUTTON_RELEASE_EVENT && event.button == 3) || event.type == GRAB_BROKEN_EVENT) {
            const bool didDrag = this->stylus2Dragged;
            const bool wasAlreadySel = this->stylus2WasAlreadySelect;
            this->stylus2SelectActive = false;
            this->stylus2Dragged = false;
            this->modifier3 = false;
            if (didDrag) {
                this->deviceClassPressed = false;
                this->actionEnd(event);
            } else if (wasAlreadySel) {
                auto* ctrl = xournal->view->getControl();
                ctrl->selectTool(xournal->view->getLastNonSelectTool());
            }
            return true;
        }
    }

    // Track native Stylus Button 1 (button 2) tap-to-toggle Eraser <-> previous tool
    if (event.deviceClass == INPUT_DEVICE_PEN && event.button == 2) {
        if (event.type == BUTTON_PRESS_EVENT) {
            this->stylus1PressTimeUs = g_get_monotonic_time();
            this->stylus1UsedErasing = false;
            this->stylus1WasAlreadyEraser = (this->inputContext->getToolHandler()->getToolType() == TOOL_ERASER);
        } else if (event.type == BUTTON_RELEASE_EVENT && this->stylus1PressTimeUs > 0) {
            const gint64 heldMs = (g_get_monotonic_time() - this->stylus1PressTimeUs) / 1000;
            const bool isTap = !this->stylus1UsedErasing && heldMs < 240;
            this->stylus1PressTimeUs = 0;
            if (isTap && !spaceHeld) {
                this->modifier2 = false;
                auto* ctrl = xournal->view->getControl();
                if (this->stylus1WasAlreadyEraser) {
                    ctrl->selectTool(xournal->view->getLastNonEraserTool());
                } else {
                    ctrl->selectTool(TOOL_ERASER);
                }
                return true;
            }
        }
    }
    if (event.type == MOTION_EVENT && this->deviceClassPressed &&
        this->inputContext->getToolHandler()->getToolType() == TOOL_ERASER) {
        this->stylus1UsedErasing = true;
    }

    // Determine the pressed states of devices and associate them to the current event
    setPressedState(event);

    // Trigger start of action when pen/mouse is pressed
    if (event.type == BUTTON_PRESS_EVENT) {

        if (event.button == 1 || this->inputContext->getSettings()->getInputSystemTPCButtonEnabled()) {
            this->eventsToIgnore = this->inputContext->getSettings()->getIgnoredStylusEvents();
            if (this->eventsToIgnore > 0) {
                this->eventsToIgnore--;  // This is already the first ignored event
            } else {
                this->eventsToIgnore = -1;
                this->actionStart(event);
            }
            return true;
        }
        if (this->inputRunning) {
            // TPCButton is disabled and modifier button was pressed
            this->actionEnd(event);
            this->actionStart(event);
        } else {
            // No input running but modifier key was pressed
            // Change the tool depending on the key
            changeTool(event);

            XojPageView* currentPage = getPageAtCurrentPosition(event);
            if (currentPage) {
                PositionInputData pos = this->getInputDataRelativeToCurrentPage(currentPage, event);
                currentPage->onButtonClickEvent(pos);
            }
        }
    }

    // Trigger discrete action on double tap
    if (event.type == BUTTON_2_PRESS_EVENT || event.type == BUTTON_3_PRESS_EVENT) {
        this->actionPerform(event);
        return true;
    }

    // Trigger motion action when pen/mouse is pressed and moved
    if (event.type == MOTION_EVENT)  // mouse or pen moved
    {
        if (this->eventsToIgnore > 0) {
            this->eventsToIgnore--;
        } else if (this->eventsToIgnore == 0) {
            this->eventsToIgnore = -1;
            this->actionStart(event);
        } else {
            this->actionMotion(event);
        }
        XournalppCursor* cursor = xournal->view->getCursor();
        cursor->setInvisible(false);
        cursor->updateCursor();
    }


    // Check if enter/leave events occur in possible locations. This is a bug of the hardware (there are such devices!)
    if ((event.type == ENTER_EVENT || event.type == LEAVE_EVENT) && this->deviceClassPressed && this->lastEvent) {
        if (std::abs(event.relative.x - lastEvent.relative.x) > 100 ||
            std::abs(event.relative.y - lastEvent.relative.y) > 100) {
            g_message("Discard impossible event - this is a sign of bugged hardware or drivers");
            return true;
        }
    }

    // Notify if pen enters/leaves widget
    if (event.type == ENTER_EVENT && !this->inputRunning) {
        this->actionEnterWindow(event);
    }
    if (event.type == LEAVE_EVENT) {
        this->inputContext->getHandRecognition()->unblock();
        this->actionLeaveWindow(event);
    }

    // Trigger end of action if pen tip leaves screen or mouse button is released
    if (event.type == BUTTON_RELEASE_EVENT) {
        if (event.button == 1 || this->inputContext->getSettings()->getInputSystemTPCButtonEnabled()) {
            if (this->eventsToIgnore < 0) {
                this->actionEnd(event);
            } else {
                this->eventsToIgnore = -1;
            }
            return true;
        }
        if (this->inputRunning) {
            // TPCButton is disabled and modifier button was released
            this->actionEnd(event);
            this->actionStart(event);
        } else {
            // No input running but modifier key was pressed
            // Change the tool depending on the key
            changeTool(event);
        }
    }

    // If we loose our Grab on the device end the current action
    if (event.type == GRAB_BROKEN_EVENT && this->deviceClassPressed) {
        // TODO(fabian): We may need to update pressed state manually here
        this->actionEnd(event);
        return true;
    }

    return false;
}

void StylusInputHandler::setPressedState(InputEvent const& event) {
    XojPageView* currentPage = getPageAtCurrentPosition(event);

    this->inputContext->getXournal()->view->getCursor()->setInsidePage(currentPage != nullptr);

    if (event.type == BUTTON_PRESS_EVENT)  // mouse button pressed or pen touching surface
    {
        switch (event.button) {
            case 1:
                if (this->inputContext->getSettings()->getIgnoredStylusEvents() <= 0) {
                    this->deviceClassPressed = true;
                }
                break;
            case 2:
                this->modifier2 = true;
                break;
            case 3:
                this->modifier3 = true;
            default:
                break;
        }
    } else if (event.type == MOTION_EVENT) {
        if (this->eventsToIgnore == 0) {
            this->deviceClassPressed = true;
        }
    } else if (event.type == BUTTON_RELEASE_EVENT)  // mouse button released or pen not touching surface anymore
    {
        switch (event.button) {
            case 1:
                this->deviceClassPressed = false;
                break;
            case 2:
                this->modifier2 = false;
                if (this->inputContext->getSettings()->getInputSystemTPCButtonEnabled()) {
                    this->deviceClassPressed = false;
                }
                break;
            case 3:
                this->modifier3 = false;
                if (this->inputContext->getSettings()->getInputSystemTPCButtonEnabled()) {
                    this->deviceClassPressed = false;
                }
            default:
                break;
        }
    }
}

auto StylusInputHandler::changeTool(InputEvent const& event) -> bool {
    Settings* settings = this->inputContext->getSettings();
    ToolHandler* toolHandler = this->inputContext->getToolHandler();
    bool toolChanged = false;

    if (event.deviceClass == INPUT_DEVICE_PEN && this->modifier2)
        toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_STYLUS_ONE);
    else if (event.deviceClass == INPUT_DEVICE_PEN && this->modifier3)
        toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_STYLUS_TWO);
    else if (event.deviceClass == INPUT_DEVICE_ERASER)
        toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_ERASER);
    else
        toolChanged = toolHandler->pointActiveToolToToolbarTool();

    if (toolChanged) {
        ToolType toolType = toolHandler->getToolType();
        if (toolType == TOOL_TEXT)
            toolHandler->selectTool(toolType);
        toolHandler->fireToolChanged();
    }

    return true;
}
