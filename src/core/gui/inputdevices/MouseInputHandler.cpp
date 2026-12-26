//
// Created by ulrich on 08.04.19.
//

#include "MouseInputHandler.h"

#include <cmath>  // for hypot

#include "control/Control.h"                   // for Control
#include "control/StylusHotkeyManager.h"       // for StylusHotkeyManager
#include "control/SyncTexClient.h"             // for SyncTexClient
#include "control/ToolHandler.h"               // for ToolHandler
#include "control/tools/EditSelection.h"       // for EditSelection
#include "control/settings/SettingsEnums.h"    // for Button, BUTTON_MOUSE_M...
#include "gui/PageView.h"                      // for XojPageView
#include "gui/Win32DarkTitlebar.h"             // for recordStylusRightButtonActivity
#include "gui/XournalView.h"                   // for XournalView
#include "gui/XournalppCursor.h"               // for XournalppCursor
#include "gui/inputdevices/InputEvents.h"      // for InputEvent, BUTTON_PRE...
#include "gui/inputdevices/PenInputHandler.h"  // for PenInputHandler
#include "gui/widgets/XournalWidget.h"         // for GtkXournal
#include "model/XojPage.h"                     // for XojPage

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

    // Plain Ctrl + Left Click -> SyncTeX reverse search on PDF-backed pages
    if (event.type == BUTTON_PRESS_EVENT && event.button == 1 && !spaceHeld && !eyeglassActive &&
        !xournal->view->isSpaceBtnZoomActive() && (event.state & GDK_CONTROL_MASK) != 0 &&
        (event.state & (GDK_SHIFT_MASK | GDK_MOD1_MASK)) == 0) {
        bool hitSelection = false;
        if (xournal->selection) {
            PositionInputData selPos = this->getInputDataRelativeToCurrentPage(xournal->selection->getView(), event);
            hitSelection =
                    xournal->selection->getSelectionTypeForPos(selPos.x, selPos.y, xournal->view->getZoom()) !=
                    CURSOR_SELECTION_NONE;
        }
        if (!hitSelection) {
            if (XojPageView* pv = getPageAtCurrentPosition(event); pv && !pv->getTextEditor()) {
                PageRef page = pv->getPage();
                if (page && page->getBackgroundType().isPdfPage() && page->getPdfPageNr() != npos) {
                    PositionInputData relPos = this->getInputDataRelativeToCurrentPage(pv, event);
                    const double zoom = xournal->view->getZoom();
                    this->syncTexPending = true;
                    this->syncTexDownAbsX = event.absolute.x;
                    this->syncTexDownAbsY = event.absolute.y;
                    this->syncTexPdfPage = page->getPdfPageNr() + 1;
                    this->syncTexPageX = relPos.x / zoom;
                    this->syncTexPageY = relPos.y / zoom;
                    return true;
                }
            }
        }
    }
    if (this->syncTexPending) {
        if (event.type == MOTION_EVENT) {
            if (std::hypot(event.absolute.x - this->syncTexDownAbsX, event.absolute.y - this->syncTexDownAbsY) >= 5.0) {
                this->syncTexPending = false;
            }
            return true;
        }
        if (event.type == BUTTON_RELEASE_EVENT && event.button == 1) {
            this->syncTexPending = false;
            zournal::SyncTexClient::reverseSearchAsync(ctrl, this->syncTexPdfPage, this->syncTexPageX,
                                                       this->syncTexPageY);
            return true;
        }
    }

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
    // Deterministic state machine: zero stray dot, zero context/system menu,
    // immediate hold-and-drag lasso, 0 ms tap=Selection<->Prev, double-tap=Redo!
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
                if (this->rightBtnSelectActive || this->inputRunning) {
                    this->resetTransientState();
                }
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
                } else if (outcome.startImmediateSelection) {
                    this->rightBtnDragged = true;
                    this->pressedButton = 3;
                    this->deviceClassPressed = true;
                    this->modifier3 = false;
                    this->actionStart(event);
                    XournalppCursor* cursor = xournal->view->getCursor();
                    cursor->setInsidePage(getPageAtCurrentPosition(event) != nullptr);
                    cursor->setInvisible(false);
                    cursor->updateCursor();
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
                XournalppCursor* cursor = xournal->view->getCursor();
                cursor->setMouseDown(false);
                cursor->setInvisible(false);
                cursor->setInsidePage(getPageAtCurrentPosition(event) != nullptr);
                cursor->updateCursor();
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
            XournalppCursor* cursor = xournal->view->getCursor();
            cursor->setInsidePage(getPageAtCurrentPosition(event) != nullptr);
            cursor->setInvisible(false);
            cursor->updateCursor();
            return true;
        }
        if (event.type == LEAVE_EVENT || event.type == GRAB_BROKEN_EVENT) {
            this->resetTransientState();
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
        XournalppCursor* cursor = xournal->view->getCursor();
        cursor->setInsidePage(getPageAtCurrentPosition(event) != nullptr);
        cursor->setInvisible(false);
        cursor->updateCursor();
    }
    if (event.type == LEAVE_EVENT) {
        if (this->rightBtnSelectActive || this->dragZoomActive) {
            this->resetTransientState();
            if (shm) {
                shm->cancelAllHolds();
            }
        }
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
    if (event.type == GRAB_BROKEN_EVENT) {
        this->resetTransientState();
        if (shm) {
            shm->cancelAllHolds();
        }
        return true;
    }

    return false;
}

void MouseInputHandler::resetTransientState() {
    this->syncTexPending = false;
    if (this->dragZoomActive) {
        this->pressedButton = BUTTON_NONE;
        this->endDragZoom();
    }
    const bool wasRunning = this->inputRunning || this->rightBtnDragged;
    this->rightBtnSelectActive = false;
    this->rightBtnDragged = false;
    this->pressedButton = BUTTON_NONE;
    this->deviceClassPressed = false;
    this->modifier2 = false;
    this->modifier3 = false;
    if (wasRunning) {
        if (this->lastEvent) {
            this->actionEnd(this->lastEvent);
        }
        this->sequenceStartPage = nullptr;
        this->inputRunning = false;
    }
    if (this->inputContext && this->inputContext->getXournal() && this->inputContext->getXournal()->view) {
        XournalppCursor* cursor = this->inputContext->getXournal()->view->getCursor();
        cursor->setMouseDown(false);
        cursor->setInvisible(false);
        cursor->updateCursor();
    }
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
