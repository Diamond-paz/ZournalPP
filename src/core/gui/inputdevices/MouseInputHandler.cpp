//
// Created by ulrich on 08.04.19.
//

#include "MouseInputHandler.h"

#include "control/Control.h"                   // for Control
#include "control/StylusHotkeyManager.h"       // for StylusHotkeyManager
#include "control/ToolHandler.h"               // for ToolHandler
#include "control/tools/EditSelection.h"       // for EditSelection
#include "control/settings/SettingsEnums.h"    // for Button, BUTTON_MOUSE_M...
#include "gui/Win32DarkTitlebar.h"             // for recordStylusRightButtonActivity
#include "gui/XournalView.h"                   // for XournalView
#include "gui/XournalppCursor.h"               // for XournalppCursor
#include "gui/inputdevices/InputEvents.h"      // for InputEvent, BUTTON_PRE...
#include "gui/inputdevices/PenInputHandler.h"  // for PenInputHandler
#include "gui/widgets/XournalWidget.h"         // for GtkXournal

#include "InputContext.h"  // for InputContext
#include "InputUtils.h"    // for InputUtils

class Settings;
class XojPageView;

MouseInputHandler::MouseInputHandler(InputContext* inputContext): PenInputHandler(inputContext) {}

MouseInputHandler::~MouseInputHandler() = default;

auto MouseInputHandler::handleImpl(InputEvent const& event) -> bool {
    // Only handle events when there is no active gesture
    GtkXournal* xournal = inputContext->getXournal();
    auto* ctrl = xournal->view->getControl();
    auto* shm = ctrl->getStylusHotkeyManager();

    // Zournal++ Okular-style middle-button drag-to-zoom (button 2) + Hold Z Eyeglass / Space+Btn zoom
    const bool spaceHeld = xournal->view->isSpaceHeld();
    const bool eyeglassActive = xournal->view->isEyeglassModeActive() && !spaceHeld;
    const bool zoomModeClick =
            (event.button == 1 && (eyeglassActive || xournal->view->isSpaceBtnZoomActive())) ||
            (spaceHeld && event.button == 3);
    if (event.type == BUTTON_PRESS_EVENT && (event.button == 2 || zoomModeClick)) {
        if (event.button == 3) {
            zournal::win32::recordStylusRightButtonActivity();
        }
        pressedButton = event.button;
        this->beginDragZoom(event);
        return true;
    }
    if (event.type == MOTION_EVENT && this->dragZoomActive) {
        this->updateDragZoom(event);
        return true;
    }
    if ((event.type == BUTTON_RELEASE_EVENT && event.button == pressedButton && this->dragZoomActive) ||
        (event.type == GRAB_BROKEN_EVENT && this->dragZoomActive)) {
        pressedButton = BUTTON_NONE;
        this->endDragZoom();
        return true;
    }

    // Zournal++ Button 3 (Huion Stylus Button 2 right-click emulation):
    // Deterministic state machine: zero stray dot, zero context/system menu!
    if (event.button == 3 && !spaceHeld) {
        zournal::win32::recordStylusRightButtonActivity();
        if (event.type == BUTTON_2_PRESS_EVENT || event.type == BUTTON_3_PRESS_EVENT) {
            return true;
        }
        bool hitExistingSelection = false;
        if (event.type == BUTTON_PRESS_EVENT && xournal->selection) {
            PositionInputData selPos =
                    this->getInputDataRelativeToCurrentPage(xournal->selection->getView(), event);
            hitExistingSelection =
                    xournal->selection->getSelectionTypeForPos(selPos.x, selPos.y, xournal->view->getZoom()) !=
                    CURSOR_SELECTION_NONE;
        }
        if (!hitExistingSelection && shm) {
            if (event.type == BUTTON_PRESS_EVENT) {
                this->rightBtnSelectActive = true;
                this->rightBtnDragged = false;
                this->rightBtnPressEvent = event;
                auto outcome = shm->onButtonDown(zournal::LogicalStylusButton::BTN2, event.button,
                                                 event.absolute.x, event.absolute.y, spaceHeld,
                                                 std::string(event.deviceName), GDK_SOURCE_MOUSE, "");
                if (outcome.startDragZoom) {
                    this->rightBtnSelectActive = false;
                    this->pressedButton = 3;
                    this->beginDragZoom(event);
                }
                return true;
            }
            if (event.type == BUTTON_RELEASE_EVENT || event.type == GRAB_BROKEN_EVENT) {
                const bool didDrag = this->rightBtnDragged;
                this->rightBtnSelectActive = false;
                this->rightBtnDragged = false;
                this->modifier3 = false;
                if (didDrag) {
                    this->pressedButton = BUTTON_NONE;
                    this->deviceClassPressed = false;
                    this->actionEnd(event);
                }
                shm->onButtonUp(zournal::LogicalStylusButton::BTN2);
                return true;
            }
        }
    }
    if (this->rightBtnSelectActive && shm) {
        if (event.type == MOTION_EVENT) {
            auto mo = shm->onButtonMotion(zournal::LogicalStylusButton::BTN2, event.absolute.x, event.absolute.y);
            if (mo.startSelectionDrag && !this->rightBtnDragged) {
                this->rightBtnDragged = true;
                this->pressedButton = 3;
                this->deviceClassPressed = true;
                this->modifier3 = false;
                this->actionStart(this->rightBtnPressEvent);
                this->actionMotion(event);
            } else if (this->rightBtnDragged) {
                this->actionMotion(event);
            }
            return true;
        }
        if (event.type == LEAVE_EVENT || event.type == GRAB_BROKEN_EVENT) {
            if (this->rightBtnDragged) {
                this->pressedButton = BUTTON_NONE;
                this->deviceClassPressed = false;
                this->actionEnd(event);
            }
            this->rightBtnSelectActive = false;
            this->rightBtnDragged = false;
            this->modifier3 = false;
            shm->cancelAllHolds();
            return true;
        }
    }

    // Determine the pressed states of devices and associate them to the current event
    setPressedState(event);

    /*
     * Trigger start action
     */
    // Trigger start of action when pen/mouse is pressed
    if (event.type == BUTTON_PRESS_EVENT) {
        if (pressedButton == BUTTON_NONE || !inputRunning) {
            pressedButton = event.button;
            this->actionStart(event);
        } else if (event.button == pressedButton) {
            g_warning("MouseInputHandler: Double BUTTON_PRESS_EVENT on button %u", event.button);
        }
        return true;
    }

    if (event.type == BUTTON_2_PRESS_EVENT || event.type == BUTTON_3_PRESS_EVENT) {
        this->actionPerform(event);
        return true;
    }

    /*
     * Trigger motion actions
     */
    // Trigger motion action when pen/mouse is pressed and moved
    if (event.type == MOTION_EVENT)  // mouse or pen moved
    {
        this->actionMotion(event);
        XournalppCursor* cursor = xournal->view->getCursor();
        cursor->setInvisible(false);
        cursor->updateCursor();
    }

    // Notify if mouse enters/leaves widget
    if (event.type == ENTER_EVENT) {
        this->actionEnterWindow(event);
    }
    if (event.type == LEAVE_EVENT) {
        // this->inputContext->unblockDevice(InputContext::TOUCHSCREEN);
        // this->inputContext->getHandRecognition()->unblock();
        this->actionLeaveWindow(event);
    }

    // Trigger end of action if mouse button is released
    if (event.type == BUTTON_RELEASE_EVENT) {
        if (event.button == pressedButton) {
            pressedButton = BUTTON_NONE;
            this->actionEnd(event);
        }
        return true;
    }

    // If we loose our Grab on the device end the current action
    if (event.type == GRAB_BROKEN_EVENT && this->deviceClassPressed) {
        // TODO(fabian): We may need to update pressed state manually here
        pressedButton = BUTTON_NONE;
        this->actionEnd(event);
        return true;
    }

    return false;
}

void MouseInputHandler::setPressedState(InputEvent const& event) {
    XojPageView* currentPage = getPageAtCurrentPosition(event);

    this->inputContext->getXournal()->view->getCursor()->setInsidePage(currentPage != nullptr);

    if (event.type == BUTTON_PRESS_EVENT)  // mouse button pressed or pen touching surface
    {
        this->deviceClassPressed = true;

        switch (event.button) {
            case 2:
                this->modifier2 = true;
                break;
            case 3:
                this->modifier3 = true;
            default:
                break;
        }
    }
    if (event.type == BUTTON_RELEASE_EVENT)  // mouse button released or pen not touching surface anymore
    {
        this->deviceClassPressed = false;

        switch (event.button) {
            case 2:
                this->modifier2 = false;
                break;
            case 3:
                this->modifier3 = false;
            default:
                break;
        }
    }
}

auto MouseInputHandler::changeTool(InputEvent const& event) -> bool {
    Settings* settings = this->inputContext->getSettings();
    ToolHandler* toolHandler = this->inputContext->getToolHandler();
    bool isClickOnSelection = this->inputContext->getXournal()->selection;
    bool toolChanged = false;

    if (!isClickOnSelection) {
        if (modifier2) {
            toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_MOUSE_MIDDLE);
        } else if (modifier3) {
            toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_MOUSE_RIGHT);
        } else {
            toolChanged = InputUtils::applyButton(toolHandler, settings, Button::BUTTON_MOUSE_LEFT);
        }
    } else {
        toolChanged = toolHandler->pointActiveToolToToolbarTool();
    }

    if (toolChanged) {
        ToolType toolType = toolHandler->getToolType();
        if (toolType == TOOL_TEXT) {
            toolHandler->selectTool(toolType);
        }
        toolHandler->fireToolChanged();
    }

    return true;
}

void MouseInputHandler::onBlock() {}
