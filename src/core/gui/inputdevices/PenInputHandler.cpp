//
// Created by ulrich on 06.04.19.
//

#include "PenInputHandler.h"

#include <algorithm>  // for max, min
#include <cmath>      // for abs, atan, sqrt
#include <thread>     // for thread
#include <utility>    // for move

#include <glib.h>     // for gdouble, gint, g_message
#include <gtk/gtk.h>  // for gtk_adjustment_get_value

#include "control/Control.h"                    // for Control
#include "control/StylusHotkeyManager.h"        // for StylusHotkeyManager
#include "control/SyncTexClient.h"              // for SyncTexClient
#include "control/ToolEnums.h"                  // for TOOL_HAND, TOOL_IMAGE
#include "control/ToolHandler.h"                // for ToolHandler
#include "control/jobs/XournalScheduler.h"      // for XournalScheduler
#include "control/settings/Settings.h"          // for Settings
#include "control/tools/CursorSelectionType.h"  // for CursorSelectionType
#include "control/tools/EditSelection.h"        // for EditSelection
#include "control/zoom/ZoomControl.h"           // for ZoomControl
#include "gui/Layout.h"                         // for Layout
#include "gui/PageView.h"                       // for XojPageView
#include "gui/Win32DarkTitlebar.h"              // for isPenInUse
#include "gui/XournalView.h"                    // for XournalView
#include "gui/XournalppCursor.h"                // for XournalppCursor
#include "gui/scroll/ScrollHandling.h"          // for ScrollHandling
#include "gui/widgets/XournalWidget.h"          // for GtkXournal
#include "model/Point.h"                        // for Point, Point::NO_PRES...
#include "model/XojPage.h"                      // for XojPage
#include "util/Assert.h"                        // for xoj_assert
#include "util/Point.h"                         // for Point
#include "util/Util.h"                          // for execInUiThread
#include "util/safe_casts.h"

#include "AbstractInputHandler.h"  // for AbstractInputHandler
#include "InputContext.h"          // for InputContext
#include "PositionInputData.h"     // for PositionInputData
#include "config-debug.h"          // for DEBUG_INPUT

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

#define WIDGET_SCROLL_BORDER 25

PenInputHandler::PenInputHandler(InputContext* inputContext): AbstractInputHandler(inputContext) {}

PenInputHandler::~PenInputHandler() { stopScrollTick(); }

void PenInputHandler::updateLastEvent(InputEvent const& event) {
    if (!event) {
        return;
    }
    this->lastEvent = event;
    if (getPageAtCurrentPosition(event)) {
        this->lastHitEvent = event;
    }
}

bool PenInputHandler::wrapCursorAtMonitorEdgeWin32(double& refX, double& refY, double curX, double curY,
                                                   bool wrapHorizontal, bool wrapVertical) {
#ifdef _WIN32
    POINT pt{static_cast<LONG>(std::lround(curX)), static_cast<LONG>(std::lround(curY))};
    HMONITOR mon = MonitorFromPoint(pt, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{};
    mi.cbSize = sizeof(mi);
    if (!mon || !GetMonitorInfoW(mon, &mi)) {
        return false;
    }
    const RECT r = mi.rcMonitor;
    constexpr LONG kEdge = 2;
    constexpr LONG kInset = 6;
    LONG newX = pt.x;
    LONG newY = pt.y;
    bool wrapped = false;

    if (wrapHorizontal && (r.right - r.left) > 32) {
        if (pt.x <= r.left + kEdge) {
            newX = r.right - kInset;
            wrapped = true;
        } else if (pt.x >= r.right - 1 - kEdge) {
            newX = r.left + kInset;
            wrapped = true;
        }
    }
    if (wrapVertical && (r.bottom - r.top) > 32) {
        if (pt.y <= r.top + kEdge) {
            newY = r.bottom - kInset;
            wrapped = true;
        } else if (pt.y >= r.bottom - 1 - kEdge) {
            newY = r.top + kInset;
            wrapped = true;
        }
    }

    if (wrapped) {
        SetCursorPos(newX, newY);
        refX += static_cast<double>(newX - pt.x);
        refY += static_cast<double>(newY - pt.y);
        return true;
    }
#else
    (void)refX;
    (void)refY;
    (void)curX;
    (void)curY;
    (void)wrapHorizontal;
    (void)wrapVertical;
#endif
    return false;
}

void PenInputHandler::ensureScrollTick() {
    if (this->scrollTickId != 0) {
        return;
    }
    if (auto* view = this->inputContext ? this->inputContext->getView() : nullptr) {
        if (GtkWidget* w = view->getWidget()) {
            this->lastTickTimeUs = g_get_monotonic_time();
            this->scrollTickId = gtk_widget_add_tick_callback(w, &PenInputHandler::onScrollFrameTick, this, nullptr);
        }
    }
}

void PenInputHandler::stopScrollTick() {
    if (this->scrollTickId != 0) {
        if (auto* view = this->inputContext ? this->inputContext->getView() : nullptr) {
            if (GtkWidget* w = view->getWidget()) {
                gtk_widget_remove_tick_callback(w, this->scrollTickId);
            }
        }
        this->scrollTickId = 0;
    }
}

void PenInputHandler::stopKineticPan() {
    this->kineticCoasting = false;
    this->kineticVelX = 0.0;
    this->kineticVelY = 0.0;
    this->pendingScrollX = 0.0;
    this->pendingScrollY = 0.0;
    this->panHistory.clear();
    if (!this->handDragging) {
        stopScrollTick();
    }
}

void PenInputHandler::beginHandDrag(InputEvent const& event) {
    stopKineticPan();
    if (auto* view = this->inputContext ? this->inputContext->getView() : nullptr) {
        view->stopSmoothScroll();
        view->notifySpacePanOrZoomUsed();
    }
    this->handDragging = true;
    this->scrollStartPosition = event.absolute;
    ensureScrollTick();
}

void PenInputHandler::endHandDrag() {
    if (!this->handDragging) {
        return;
    }
    this->handDragging = false;

    const gint64 nowUs = g_get_monotonic_time();
    while (!this->panHistory.empty() && (nowUs - this->panHistory.front().timeUs) > 95000) {
        this->panHistory.pop_front();
    }

    if (this->panHistory.size() >= 2) {
        double sumDx = 0.0;
        double sumDy = 0.0;
        for (const auto& s: this->panHistory) {
            sumDx += s.dx;
            sumDy += s.dy;
        }
        const double spanSec =
                std::max(0.012, static_cast<double>(nowUs - this->panHistory.front().timeUs) / 1e6);
        double vx = sumDx / spanSec;
        double vy = sumDy / spanSec;
        const double speed = std::hypot(vx, vy);
        if (speed > 80.0) {
            constexpr double kMaxSpeed = 3800.0;
            if (speed > kMaxSpeed) {
                vx *= kMaxSpeed / speed;
                vy *= kMaxSpeed / speed;
            }
            this->kineticVelX = vx;
            this->kineticVelY = vy;
            this->kineticCoasting = true;
            this->lastTickTimeUs = nowUs;
            ensureScrollTick();
            return;
        }
    }

    if (std::abs(this->pendingScrollX) < 0.01 && std::abs(this->pendingScrollY) < 0.01) {
        stopScrollTick();
    }
}

gboolean PenInputHandler::onScrollFrameTick(GtkWidget*, GdkFrameClock*, gpointer data) {
    auto* self = static_cast<PenInputHandler*>(data);
    if (!self || !self->inputContext) {
        return G_SOURCE_REMOVE;
    }
    GtkXournal* xournal = self->inputContext->getXournal();
    if (!xournal || !xournal->layout) {
        self->scrollTickId = 0;
        return G_SOURCE_REMOVE;
    }

    const gint64 nowUs = g_get_monotonic_time();
    const double dt = std::clamp(static_cast<double>(nowUs - self->lastTickTimeUs) / 1e6, 0.001, 0.05);
    self->lastTickTimeUs = nowUs;

    if (std::abs(self->pendingScrollX) >= 0.01 || std::abs(self->pendingScrollY) >= 0.01) {
        const double dx = self->pendingScrollX;
        const double dy = self->pendingScrollY;
        self->pendingScrollX = 0.0;
        self->pendingScrollY = 0.0;
        xournal->layout->scrollRelative(dx, dy);
    }

    if (self->kineticCoasting) {
        auto* sh = self->inputContext->getScrollHandling();
        const double prevH = gtk_adjustment_get_value(sh->getHorizontal());
        const double prevV = gtk_adjustment_get_value(sh->getVertical());

        xournal->layout->scrollRelative(self->kineticVelX * dt, self->kineticVelY * dt);

        const double newH = gtk_adjustment_get_value(sh->getHorizontal());
        const double newV = gtk_adjustment_get_value(sh->getVertical());

        // OvershootAlwaysOff: kill velocity axis immediately if clamped at document edge
        if (std::abs(newH - prevH) < 0.01 && std::abs(self->kineticVelX * dt) > 0.25) {
            self->kineticVelX = 0.0;
        }
        if (std::abs(newV - prevV) < 0.01 && std::abs(self->kineticVelY * dt) > 0.25) {
            self->kineticVelY = 0.0;
        }

        // Smooth Okular-style exponential deceleration (DecelerationFactor ~= 0.3)
        const double decay = std::exp(-3.8 * dt);
        self->kineticVelX *= decay;
        self->kineticVelY *= decay;

        if (std::hypot(self->kineticVelX, self->kineticVelY) < 12.0) {
            self->kineticCoasting = false;
            self->kineticVelX = 0.0;
            self->kineticVelY = 0.0;
        }
    }

    if (!self->handDragging && !self->kineticCoasting && std::abs(self->pendingScrollX) < 0.01 &&
        std::abs(self->pendingScrollY) < 0.01) {
        self->scrollTickId = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

void PenInputHandler::handleScrollEvent(InputEvent const& event) {
    // Okular-style DragStartDistance = 0: accumulate every sub-pixel delta smoothly without ever dropping moves!
    double dx = this->scrollStartPosition.x - event.absolute.x;
    double dy = this->scrollStartPosition.y - event.absolute.y;
    if (std::abs(dx) < 0.05 && std::abs(dy) < 0.05) {
        return;
    }

    // Reject sudden coordinate warps (e.g. stylus re-entry / absolute digitizer jump near screen edges)
    if (std::hypot(dx, dy) > 400.0) {
        this->scrollStartPosition = event.absolute;
        return;
    }

    dx = std::clamp(dx, -220.0, 220.0);
    dy = std::clamp(dy, -220.0, 220.0);

    this->pendingScrollX += dx;
    this->pendingScrollY += dy;
    this->scrollStartPosition = event.absolute;

    const gint64 nowUs = g_get_monotonic_time();
    this->panHistory.push_back(PanSample{dx, dy, nowUs});
    while (this->panHistory.size() > 24 ||
           (!this->panHistory.empty() && (nowUs - this->panHistory.front().timeUs) > 100000)) {
        this->panHistory.pop_front();
    }

    ensureScrollTick();
}

void PenInputHandler::beginDragZoom(InputEvent const& event) {
    stopKineticPan();
    this->inputContext->focusWidget();

    XournalView* view = this->inputContext->getView();
    view->stopSmoothScroll();
    view->notifySpacePanOrZoomUsed();
    Control* control = view->getControl();
    ZoomControl* zoom = control->getZoomControl();
    if (!zoom || zoom->isZoomPresentationMode()) {
        return;
    }

    if (zoom->isZoomFitMode()) {
        zoom->setZoomFitMode(false);
    }

    GtkWidget* viewport = gtk_widget_get_parent(view->getWidget());
    GtkWidget* scrolledWin = viewport ? gtk_widget_get_parent(viewport) : view->getWidget();
    const auto anchor = Util::toWidgetCoords(scrolledWin, event.absolute);

    zoom->startZoomSequence(anchor);
    this->dragZoomActive = true;
    this->dragZoomLastRootY = event.absolute.y;
}

void PenInputHandler::updateDragZoom(InputEvent const& event) {
    if (!this->dragZoomActive) {
        return;
    }
    double deltaY = this->dragZoomLastRootY - event.absolute.y;
    this->dragZoomLastRootY = event.absolute.y;

    deltaY = std::clamp(deltaY, -120.0, 120.0);

    if (std::abs(deltaY) < 0.1) {
        return;
    }

    // Okular continuous drag-zoom formula: drag UP zooms IN, drag DOWN zooms OUT
    const double factor = std::clamp(1.0 + deltaY / 500.0, 0.5, 2.0);
    ZoomControl* zoom = this->inputContext->getView()->getControl()->getZoomControl();
    if (zoom && zoom->isZoomSequenceActive()) {
        zoom->zoomSequenceChange(zoom->getZoom() * factor, false);
    }
}

void PenInputHandler::endDragZoom() {
    if (!this->dragZoomActive) {
        return;
    }
    this->dragZoomActive = false;
    Control* control = this->inputContext->getView()->getControl();
    if (ZoomControl* zoom = control->getZoomControl(); zoom && zoom->isZoomSequenceActive()) {
        zoom->endZoomSequence();
    }
    // Trigger one crisp high-resolution rerender immediately upon button release!
    if (auto* sched = control->getScheduler()) {
        sched->unblockRerenderZoom();
    }
}

void PenInputHandler::beginButtonDragZoom(InputEvent const& event) {
    this->zoomButton = event.button;
    this->beginDragZoom(event);
}

bool PenInputHandler::handleMagnifyingGlass(InputEvent const& event) {
    XournalView* view = this->inputContext->getView();
    const bool isMouse = event.deviceClass == INPUT_DEVICE_MOUSE;

    switch (event.type) {
        case BUTTON_PRESS_EVENT:
            if (event.button == 3 && view->isSpaceHeld()) {
                zournal::win32::recordStylusRightButtonActivity();
                // The button of a pen can be pressed while it hovers: wait for the tip, or for a movement of the mouse
                this->zoomPrepared = true;
                this->zoomPressEvent = event;
                view->setSpaceBtnZoomActive(true);
                if (this->inputContext->isTipDown()) {
                    this->zoomButton = 1;
                    this->beginDragZoom(event);
                }
                return true;
            }
            if ((event.button == 1 && view->isMagnifyingGlassActive()) || (event.button == 2 && isMouse)) {
                this->beginButtonDragZoom(event);
                return true;
            }
            return false;
        case MOTION_EVENT:
            if (this->zoomPrepared && !this->dragZoomActive && this->inputContext->isButtonFromMouse()) {
                this->zoomButton = 1;
                this->beginDragZoom(this->zoomPressEvent);
            }
            if (!this->dragZoomActive) {
                return false;
            }
            this->updateDragZoom(event);
            return true;
        case BUTTON_RELEASE_EVENT:
            if (this->zoomPrepared && event.button == 3) {
                this->zoomPrepared = false;
                view->setSpaceBtnZoomActive(false);
                this->inputContext->endHeldDragZoom();
                return true;
            }
            if (this->dragZoomActive && event.button == this->zoomButton) {
                this->zoomButton = 0;
                this->endDragZoom();
                return true;
            }
            return false;
        case GRAB_BROKEN_EVENT:
            if (!this->dragZoomActive) {
                return false;
            }
            this->resetMagnifyingGlass();
            return true;
        default:
            return false;
    }
}

void PenInputHandler::resetMagnifyingGlass() {
    if (this->zoomPrepared) {
        this->zoomPrepared = false;
        this->inputContext->getView()->setSpaceBtnZoomActive(false);
    }
    this->zoomButton = 0;
    this->endDragZoom();
}

void PenInputHandler::beginHeldDragZoom(InputEvent const& event) {
    if (!this->handDragging) {
        return;
    }
    this->handDragging = false;
    this->sequenceStartPage = nullptr;
    this->deviceClassPressed = false;
    this->inputRunning = false;
    this->inputContext->getView()->getCursor()->setMouseDown(false);
    this->zoomButton = 1;
    this->beginDragZoom(event);
}

bool PenInputHandler::endHeldDragZoom() {
    if (!this->dragZoomActive || this->zoomButton != 1) {
        return false;
    }
    this->zoomButton = 0;
    this->endDragZoom();
    return true;
}

void PenInputHandler::resumeAction(InputEvent const& event) {
    this->markPressed();
    this->actionStart(event);
}

bool PenInputHandler::handleSyncTexClick(InputEvent const& event) {
    constexpr double CLICK_DISTANCE = 5.0;

    if (this->syncTexPress) {
        if (event.type == MOTION_EVENT) {
            if (this->syncTexPress->absolute.distance(event.absolute) < CLICK_DISTANCE) {
                return true;
            }
            // Not a click: do what the tool does when it is dragged from there
            const InputEvent press = *this->syncTexPress;
            this->syncTexPress.reset();
            this->syncTexRefused = true;
            this->handleImpl(press);
            this->syncTexRefused = false;
            return false;
        }
        if (event.type == BUTTON_RELEASE_EVENT && event.button == 1) {
            const InputEvent press = *this->syncTexPress;
            this->syncTexPress.reset();
            if (XojPageView* pv = getPageAtCurrentPosition(press)) {
                const PositionInputData pos = this->getInputDataRelativeToCurrentPage(pv, press);
                XournalView* view = this->inputContext->getView();
                zournal::SyncTexClient::reverseSearchAsync(view->getControl(), pv->getPage()->getPdfPageNr() + 1,
                                                           pos.x / view->getZoom(), pos.y / view->getZoom());
            }
            return true;
        }
        return false;
    }

    constexpr auto MODIFIERS = GDK_CONTROL_MASK | GDK_SHIFT_MASK | GDK_MOD1_MASK;
    XournalView* view = this->inputContext->getView();
    if (event.type != BUTTON_PRESS_EVENT || event.button != 1 || (event.state & MODIFIERS) != GDK_MOD1_MASK ||
        this->syncTexRefused || view->isSpaceHeld() || view->isMagnifyingGlassActive()) {
        return false;
    }
    if (isOnSelection(event)) {
        return false;
    }
    XojPageView* pv = getPageAtCurrentPosition(event);
    if (!pv || pv->getTextEditor()) {
        return false;
    }
    const PageRef page = pv->getPage();
    if (!page || !page->getBackgroundType().isPdfPage() || page->getPdfPageNr() == npos) {
        return false;
    }
    this->syncTexPress = event;
    return true;
}

void PenInputHandler::updateCursor(InputEvent const& event) {
    XournalppCursor* cursor = this->inputContext->getView()->getCursor();
    cursor->setInsidePage(getPageAtCurrentPosition(event) != nullptr);
    cursor->setInvisible(false);
    cursor->updateCursor();
}

void PenInputHandler::cancelAction() {
    if (this->sequenceStartPage && this->lastEvent) {
        this->sequenceStartPage->onSequenceCancelEvent(this->lastEvent.deviceId);
    }
    this->sequenceStartPage = nullptr;
    this->deviceClassPressed = false;
    this->inputRunning = false;
}

bool PenInputHandler::isFreshStroke(guint32 now) const {
    constexpr guint32 ACCIDENTAL_STROKE_MS = 250;
    constexpr double ACCIDENTAL_STROKE_PX = 20.0;

    return this->inputRunning && !this->handDragging && this->inputContext->getToolHandler()->isDrawingTool() &&
           now - this->lastActionStartTimeStamp < ACCIDENTAL_STROKE_MS &&
           this->sequenceStartPosition.distance(this->lastEvent.absolute) < ACCIDENTAL_STROKE_PX;
}

void PenInputHandler::interruptAction(InputEvent const& event) {
    if (isFreshStroke(event.timestamp)) {
        cancelAction();
    }
    resetTransientState();
    stopKineticPan();
}

void PenInputHandler::restartWithHeldButton() {
    if (this->lassoButtonHeld || !isFreshStroke(this->lastEvent.timestamp) ||
        this->inputContext->getToolHandler()->getToolType() == TOOL_ERASER) {
        return;
    }
    const InputEvent start = this->sequenceStartEvent;
    const InputEvent last = this->lastEvent;
    cancelAction();
    resumeAction(start);  // This changes to the tool of the button
    actionMotion(last);
}

bool PenInputHandler::isBusy() const {
    return this->inputRunning || this->dragZoomActive || this->lassoButtonHeld || this->syncTexPress.has_value();
}

bool PenInputHandler::isOnSelection(InputEvent const& event) const {
    XournalView* view = this->inputContext->getView();
    EditSelection* sel = view->getSelection();
    if (!sel) {
        return false;
    }
    const PositionInputData pos = this->getInputDataRelativeToCurrentPage(sel->getView(), event);
    return sel->getSelectionTypeForPos(pos.x, pos.y, view->getZoom()) != CURSOR_SELECTION_NONE;
}

void PenInputHandler::beginLasso(InputEvent const& event, bool copySelection) {
    this->lasso = Lasso::RUNNING;
    this->lassoWaits = false;
    this->deviceClassPressed = true;
    this->modifier3 = copySelection;
    this->actionStart(event);
    updateCursor(event);
}

void PenInputHandler::endLasso(InputEvent const& event) {
    this->lasso = Lasso::FINISHED;
    this->deviceClassPressed = false;
    this->actionEnd(event);
}

bool PenInputHandler::handleLassoButton(InputEvent const& event) {
    constexpr auto BTN2 = zournal::LogicalStylusButton::BTN2;
    XournalView* view = this->inputContext->getView();
    auto* shm = view->getControl()->getStylusHotkeyManager();
    if (!shm) {
        return false;
    }

    if (event.button == 3 && !(view->isSpaceHeld() && !this->lassoButtonHeld)) {
        switch (event.type) {
            case BUTTON_2_PRESS_EVENT:
            case BUTTON_3_PRESS_EVENT:
                return true;
            case BUTTON_PRESS_EVENT: {
                if (this->lassoButtonHeld) {  // We have missed the last release
                    resetTransientState();
                    shm->cancelAllHolds();
                }
                interruptAction(event);
                const bool touches = this->inputContext->isTipDown();
                if (touches && isOnSelection(event)) {
                    return false;  // Move the selection
                }
                this->lassoButtonHeld = true;
                this->lassoWaits = false;
                this->lasso = Lasso::NONE;
                this->lassoPressEvent = event;
                auto outcome = shm->onButtonDown(
                        BTN2, event.button, event.absolute.x, event.absolute.y, /*spaceHeld=*/false,
                        std::string(event.deviceName),
                        event.deviceClass == INPUT_DEVICE_MOUSE ? GDK_SOURCE_MOUSE : GDK_SOURCE_PEN, "", event.timestamp);
                if (outcome.startDragZoom) {
                    this->lassoButtonHeld = false;
                    this->beginButtonDragZoom(event);
                } else if (outcome.startImmediateSelection) {
                    if (touches) {
                        beginLasso(event);
                    } else {
                        this->lassoWaits = true;
                    }
                }
                return true;
            }
            case BUTTON_RELEASE_EVENT:
                if (!this->lassoButtonHeld) {
                    return false;
                }
                if (this->lasso == Lasso::RUNNING) {
                    endLasso(event);
                }
                this->lassoButtonHeld = false;
                this->lassoWaits = false;
                this->modifier3 = false;
                shm->onButtonUp(BTN2, event.timestamp, this->lasso != Lasso::NONE);
                this->lasso = Lasso::NONE;
                view->getCursor()->setMouseDown(false);
                updateCursor(event);
                return true;
            default:
                break;
        }
    }

    if (!this->lassoButtonHeld) {
        return false;
    }

    // The tip of the pen touches the surface while the button is held
    if (event.button == 1 && shm->getAction(zournal::StylusTrigger::BTN2_HOLD) ==
                                     zournal::StylusAction::TEMP_SELECTION_HOLD) {
        if (event.type == BUTTON_PRESS_EVENT) {
            this->lassoPressEvent = event;
            if (this->lasso == Lasso::RUNNING) {
                cancelAction();  // The way to the point where the lasso is meant to start
            }
            if (this->lassoWaits) {
                beginLasso(event, isOnSelection(event));
            } else if (this->lasso != Lasso::NONE) {
                beginLasso(event);
            }
        } else if (event.type == BUTTON_RELEASE_EVENT && this->lasso == Lasso::RUNNING) {
            endLasso(event);
            updateCursor(event);
        }
        return true;
    }

    switch (event.type) {
        case MOTION_EVENT: {
            if (!this->inputContext->isButtonFromMouse() && !this->inputContext->isTipDown()) {
                updateCursor(event);  // Only on the way to the point where the tip touches down
                return true;
            }
            if (this->lassoWaits) {
                beginLasso(this->lassoPressEvent, isOnSelection(this->lassoPressEvent));
            }
            auto outcome = shm->onButtonMotion(BTN2, event.absolute.x, event.absolute.y);
            if (outcome.startSelectionDrag && this->lasso == Lasso::NONE) {
                beginLasso(this->lassoPressEvent);
            }
            if (this->lasso != Lasso::NONE) {
                this->actionMotion(event);
            }
            updateCursor(event);
            return true;
        }
        case LEAVE_EVENT:
            // Nothing to end here: the release is reported wherever the pen is, also if another device has just become the
            // one that moves the pointer
            return true;
        case PROXIMITY_OUT_EVENT:
        case GRAB_BROKEN_EVENT:
            resetTransientState();
            shm->cancelAllHolds();
            return true;
        default:
            return false;
    }
}

auto PenInputHandler::actionStart(InputEvent const& event) -> bool {
    this->inputContext->focusWidget();

    this->lastActionStartTimeStamp = event.timestamp;
    this->sequenceStartPosition = event.absolute;
    this->sequenceStartEvent = event;

    auto* stylusSettings = this->inputContext->getView()->getControl()->getStylusHotkeyManager();
    if (event.button == 1 && stylusSettings) {
        stylusSettings->onTipDown();
    }

    XojPageView* currentPage = this->getPageAtCurrentPosition(event);
    // set reference data for handling of entering/leaving page
    this->updateLastEvent(event);

    // Change the tool depending on the key
    if (!changeTool(event))
        return false;

    // Used for pressure inference
    this->lastPressure = 0.0;
    this->penPressure =
            event.tablet && stylusSettings ? stylusSettings->getPenPressure(*event.tablet) : zournal::PenPressure{};

    // Flag running input
    ToolHandler* toolHandler = this->inputContext->getToolHandler();
    ToolType toolType = toolHandler->getToolType();

    //
    if (toolType != TOOL_IMAGE) {
        this->inputRunning = true;
    } else {
        this->deviceClassPressed = false;
    }

    this->penInWidget = true;

    GtkXournal* xournal = this->inputContext->getXournal();

    XournalppCursor* cursor = xournal->view->getCursor();
    cursor->setMouseDown(true);


    // Save the starting offset when hand-tool is selected to get a reference for the scroll-offset
    if (toolType == TOOL_HAND) {
        this->beginHandDrag(event);
    } else {
        this->stopKineticPan();
    }

    this->sequenceStartPage = currentPage;

    // hand tool don't change the selection, so you can scroll e.g. with your touchscreen without remove the selection
    bool changeSelection = xournal->selection && toolHandler->getToolType() != TOOL_HAND;
    if ((event.state & GDK_SHIFT_MASK)) {
        // When tap single selection is enabled
        if (toolHandler->supportsTapFilter() && inputContext->getSettings()->getStrokeFilterEnabled()) {
            changeSelection = false;
        }
        // Selection tools does not change selection with Shift pressed
        if (isSelectToolTypeSingleLayer(toolType)) {
            changeSelection = false;
        }
    }
    if (changeSelection) {
        EditSelection* selection = xournal->selection;

        XojPageView* view = selection->getView();
        PositionInputData selectionPos = this->getInputDataRelativeToCurrentPage(view, event);

        // Check if event modifies selection instead of page
        CursorSelectionType selType =
                selection->getSelectionTypeForPos(selectionPos.x, selectionPos.y, xournal->view->getZoom());
        if (selType) {

            if (selType == CURSOR_SELECTION_MOVE && modifier3) {
                selection->copySelection();
            }

            xournal->selection->mouseDown(selType, selectionPos.x, selectionPos.y);
            return true;
        }

        xournal->view->clearSelection();
        changeTool(event);
        // stop early to prevent drawing when clicking outside of the selection with the intention of deselecting
        if (toolHandler->isDrawingTool()) {
            return true;
        }
    }

    // Forward event to page
    if (currentPage) {
        PositionInputData pos = this->getInputDataRelativeToCurrentPage(currentPage, event);
        if (pos.pressure != Point::NO_PRESSURE) {
            pressureMode = PressureMode::DEVICE_PRESSURE;
        } else if (this->inputContext->getSettings()->isPressureGuessingEnabled()) {
            pressureMode = PressureMode::INFERRED_PRESSURE;
        } else {
            pressureMode = PressureMode::NO_PRESSURE;
        }
        pos.pressure = this->filterPressure(pos, currentPage);

        return currentPage->onButtonPressEvent(pos);
    }

    return true;
}

double PenInputHandler::inferPressureValue(PositionInputData const& pos, XojPageView* page) {
    PositionInputData lastPos = getInputDataRelativeToCurrentPage(page, this->lastEvent);

    double dt = (pos.timestamp - lastPos.timestamp) / 10.0;
    double distance = xoj::util::Point<double>(pos.x, pos.y).distance(xoj::util::Point<double>(lastPos.x, lastPos.y));
    double inverseSpeed = dt / (distance + 0.001);

    // This doesn't have to be exact. Arctan is used here for its sigmoid-like shape,
    // so that lim inverseSpeed->infinity (newPressure) is some finite value.
    double newPressure = 3.142 / 2.0 + std::atan(inverseSpeed * 3.14 - 1.3);

    // This weighted average both smooths abrupt changes in newPressure caused
    // by changes to inverseSpeed and causes an initial increase in pressure.
    newPressure = std::min(newPressure, 2.0) / 5.0 + this->lastPressure * 4.0 / 5.0;

    // Handle the single-point case.
    if (distance == 0) {
        newPressure = std::sqrt(dt / 10.0) - 0.1;
    }

    this->lastPressure = newPressure;

    // Final pressure tweaks...
    return (newPressure * 1.1 + 0.8) / 2.0;
}

double PenInputHandler::filterPressure(PositionInputData const& pos, XojPageView* page) {
    if (pressureMode == PressureMode::NO_PRESSURE) {
        return Point::NO_PRESSURE;
    }

    double filteredPressure;
    if (pressureMode == PressureMode::INFERRED_PRESSURE) {
        filteredPressure = inferPressureValue(pos, page);
    } else {
        xoj_assert(pressureMode == PressureMode::DEVICE_PRESSURE);
        /**
         * On some devices, the pressure value of some events is missing. Use the last recorded pressure value then.
         */
        if (pos.pressure == Point::NO_PRESSURE) {
            g_debug("Pressure-sensitive device omitted pressure this time");
            filteredPressure = lastPressure;
        } else {
            filteredPressure = pos.pressure;
            lastPressure = pos.pressure;  // Record in case the pressure value is omitted in the next event
        }
        filteredPressure = this->penPressure.apply(filteredPressure);
    }

    Settings* settings = this->inputContext->getSettings();
    xoj_assert(settings->getMinimumPressure() >= 0.01);
    return std::max(settings->getMinimumPressure(), filteredPressure * settings->getPressureMultiplier());
}

bool PenInputHandler::isCurrentTapSelection(InputEvent const& event) const {
    if (!inputContext->getToolHandler()->supportsTapFilter()) {
        return false;
    }

    auto* settings = inputContext->getSettings();
    if (!settings->getStrokeFilterEnabled()) {
        return false;
    }

    int tapMaxDuration = 0, filterRepetitionTime = 0;
    double tapMaxDistance = NAN;  // in mm

    settings->getStrokeFilter(&tapMaxDuration, &tapMaxDistance, &filterRepetitionTime);

    const double dpmm = inputContext->getView()->getControl()->getZoomControl()->getZoom100Value() *
                        Util::DPI_NORMALIZATION_FACTOR / 25.4;
    const double dist = this->sequenceStartPosition.distance(event.absolute);

    const bool noMovement = dist < tapMaxDistance * dpmm;
    const bool fastEnoughTap = event.timestamp - this->lastActionStartTimeStamp < as_unsigned(tapMaxDuration);
    const bool notAnAftershock = event.timestamp - this->lastActionEndTimeStamp > as_unsigned(filterRepetitionTime);

    auto* selection = inputContext->getView()->getSelection();
    const bool notInSelectionDeleteButton = !selection || !selection->isDeleting();

    return noMovement && fastEnoughTap && notAnAftershock && notInSelectionDeleteButton;
}

auto PenInputHandler::actionMotion(InputEvent const& event) -> bool {
    /*
     * Workaround for misbehaving devices where Enter events are not published every time
     * This is required to disable outside scrolling again
     */
    gdouble eventX = event.relative.x;
    gdouble eventY = event.relative.y;

    GtkAdjustment* adjHorizontal = this->inputContext->getScrollHandling()->getHorizontal();
    GtkAdjustment* adjVertical = this->inputContext->getScrollHandling()->getVertical();
    double h = gtk_adjustment_get_value(adjHorizontal);
    double v = gtk_adjustment_get_value(adjVertical);
    eventX -= h;
    eventY -= v;

    GtkWidget* widget = gtk_widget_get_parent(this->inputContext->getView()->getWidget());
    gint width = gtk_widget_get_allocated_width(widget);
    gint height = gtk_widget_get_allocated_height(widget);

    if (!this->penInWidget && eventX > WIDGET_SCROLL_BORDER && eventY > WIDGET_SCROLL_BORDER &&
        eventX < width - WIDGET_SCROLL_BORDER && eventY < height - WIDGET_SCROLL_BORDER) {
        this->penInWidget = true;
    }


    GtkXournal* xournal = this->inputContext->getXournal();
    ToolHandler* toolHandler = this->inputContext->getToolHandler();

    this->changeTool(event);

    if (toolHandler->getToolType() == TOOL_HAND) {
        if (this->deviceClassPressed) {
            this->handleScrollEvent(event);
            return true;
        }
        return false;
    }

    bool isShiftDown = (event.state & GDK_SHIFT_MASK);
    bool handleSelectionMove = xournal->selection != nullptr;

    if (xournal->selection && isSelectToolTypeSingleLayer(toolHandler->getToolType()) &&
        !xournal->selection->isMoving()) {
        if (isShiftDown || this->deviceClassPressed) {
            handleSelectionMove = false;
            // Cursor mode to match the multiple-selection mode
            xournal->view->getCursor()->setMouseSelectionType(CURSOR_SELECTION_NONE);
        }
    }

    if (handleSelectionMove) {
        EditSelection* selection = xournal->selection;
        XojPageView* view = selection->getView();

        PositionInputData pos = this->getInputDataRelativeToCurrentPage(view, event);

        if (xournal->selection->isMoving()) {
            selection->mouseMove(pos.x, pos.y, pos.isAltDown());
        } else if (!isShiftDown) {
            CursorSelectionType selType = selection->getSelectionTypeForPos(pos.x, pos.y, xournal->view->getZoom());
            xournal->view->getCursor()->setMouseSelectionType(selType);
        }
        return true;
    }

    // Check if page was left / entered
    XojPageView* lastEventPage = getPageAtCurrentPosition(this->lastEvent);
    XojPageView* lastHitEventPage = getPageAtCurrentPosition(this->lastHitEvent);
    XojPageView* currentPage = getPageAtCurrentPosition(event);

    if (!toolHandler->isSinglePageTool()) {
        /*
         * Get all events where the input sequence moved from one page to another without stopping the input.
         * Only trigger once the new page was entered to ensure that an input device can leave the page temporarily.
         * For these events we need to fake an end point in the old page and a start point in the new page.
         */
        if (this->deviceClassPressed && currentPage && currentPage != sequenceStartPage && lastHitEventPage) {
#ifdef DEBUG_INPUT
            g_message("PenInputHandler: Start new input on switching page...");
#endif
            this->actionEnd(this->lastHitEvent);
            this->updateLastEvent(event);

            bool result = this->actionStart(event);
            this->updateLastEvent(event);
            return result;
        }
        /*
         * Get all events where the input sequence started outside of a page and moved into one.
         * For these events we need to fake a start point in the current page.
         */
        if (this->deviceClassPressed && currentPage && !lastEventPage && !lastHitEventPage) {
#ifdef DEBUG_INPUT
            g_message("PenInputHandler: Start new input on entering page...");
#endif
            bool result = this->actionStart(event);
            this->updateLastEvent(event);
            return result;
        }
    }

    // Update the cursor
    xournal->view->getCursor()->setInsidePage(currentPage != nullptr);

    // Selections and single-page elements will always work on one page so we need to handle them differently
    if (this->sequenceStartPage && toolHandler->isSinglePageTool()) {
        // Relay the event to the page
        PositionInputData pos = getInputDataRelativeToCurrentPage(sequenceStartPage, event);

        if (!toolHandler->acceptsOutOfPageEvents()) {
            // Enforce input to stay within page
            pos.x = std::clamp(pos.x, 0.0, static_cast<double>(sequenceStartPage->getDisplayWidth()));
            pos.y = std::clamp(pos.y, 0.0, static_cast<double>(sequenceStartPage->getDisplayHeight()));
        }

        pos.pressure = this->filterPressure(pos, sequenceStartPage);

        bool result = sequenceStartPage->onMotionNotifyEvent(pos);

        this->updateLastEvent(event);  // Update the last position of the input device
        return result;
    }

    if (currentPage && this->penInWidget) {
        // Relay the event to the page
        PositionInputData pos = getInputDataRelativeToCurrentPage(currentPage, event);
        pos.pressure = this->filterPressure(pos, currentPage);

        bool result = currentPage->onMotionNotifyEvent(pos);

        this->updateLastEvent(event);  // Update the last position of the input device
        return result;
    }

    this->updateLastEvent(event);  // Update the last position of the input device
    return false;
}

auto PenInputHandler::actionEnd(InputEvent const& event) -> bool {
    if (this->handDragging) {
        this->endHandDrag();
    }
    GtkXournal* xournal = inputContext->getXournal();
    XournalppCursor* cursor = xournal->view->getCursor();
    ToolHandler* toolHandler = inputContext->getToolHandler();
    EditSelection* selection = xournal->view->getSelection();

    cursor->setMouseDown(false);

    bool cancelAction = isCurrentTapSelection(event);

    // Holding shift (with selections) also does not imply drawing
    if (toolHandler->supportsTapFilter()) {
        if (inputContext->getSettings()->getStrokeFilterEnabled()) {
            // Tapping/Clicking in the selection delete button should still delete the selection
            cancelAction |= (event.state & GDK_SHIFT_MASK) && xournal->selection != nullptr && !selection->isDeleting();
        }
    }

    if (cancelAction) {
        // Cancel the sequence and trigger the necessary action
        XojPageView* pageUnderTap = this->sequenceStartPage ? this->sequenceStartPage : getPageAtCurrentPosition(event);
        if (pageUnderTap) {
            PositionInputData pos = getInputDataRelativeToCurrentPage(pageUnderTap, event);
            pageUnderTap->onSequenceCancelEvent(pos.deviceId);
            pageUnderTap->onTapEvent(pos);
        }
        this->sequenceStartPage = nullptr;
        this->inputRunning = false;
        this->lastActionEndTimeStamp = event.timestamp;
        return false;
    }
    this->lastActionEndTimeStamp = event.timestamp;

    if (selection) {
        selection->mouseUp();
    }

    // Selections and single-page elements will always work on one page so we need to handle them differently
    if (this->sequenceStartPage && toolHandler->isSinglePageTool()) {
        PositionInputData pos = getInputDataRelativeToCurrentPage(this->sequenceStartPage, event);
        pos.pressure = this->filterPressure(pos, this->sequenceStartPage);

        this->sequenceStartPage->onButtonReleaseEvent(pos);
    } else {
        // Relay the event to the page
        XojPageView* currentPage = getPageAtCurrentPosition(event);

        /*
         * Use the last active page if you can't find a page under the cursor position.
         * This is a workaround for input leaving the page while being active and then stopping outside.
         */
        if (!currentPage) {
            if (!this->lastHitEvent) {
                return false;
            }
            currentPage = getPageAtCurrentPosition(this->lastHitEvent);
        }

        if (currentPage) {
            PositionInputData pos = getInputDataRelativeToCurrentPage(currentPage, event);
            pos.pressure = this->filterPressure(pos, currentPage);

            currentPage->onButtonReleaseEvent(pos);
        }
    }

    // Reset the selection
    EditSelection* tmpSelection = xournal->selection;
    xournal->selection = nullptr;
    this->sequenceStartPage = nullptr;

    if (toolHandler->pointActiveToolToToolbarTool()) {
        toolHandler->fireToolChanged();
    }

    // we need this workaround so it's possible to select something with the middle button
    if (tmpSelection) {
        xournal->view->setSelection(tmpSelection);
    }

    this->inputRunning = false;

    return false;
}

void PenInputHandler::actionPerform(InputEvent const& event) {
#ifdef DEBUG_INPUT
    g_message("Discrete input action; modifier1=%s, modifier2=%s", this->modifier2 ? "true" : "false",
              this->modifier3 ? "true" : "false");
#endif

    XojPageView* currentPage = this->getPageAtCurrentPosition(event);
    if (currentPage == nullptr) {
        return;
    }

    PositionInputData pos = this->getInputDataRelativeToCurrentPage(currentPage, event);
    if (event.type == BUTTON_2_PRESS_EVENT) {
        currentPage->onButtonDoublePressEvent(pos);
    } else if (event.type == BUTTON_3_PRESS_EVENT) {
        currentPage->onButtonTriplePressEvent(pos);
    }
}

void PenInputHandler::actionLeaveWindow(InputEvent const& event) {
    if (!this->penInWidget) {
        return;
    }

    if (!this->inputContext->getSettings()->getInputSystemDrawOutsideWindowEnabled()) {
        this->penInWidget = false;
    }

    // Stop input sequence if the tool is not a selection tool
    ToolHandler* toolHandler = this->inputContext->getToolHandler();
    if (this->inputRunning && !toolHandler->isSinglePageTool()) {
        if (!this->inputContext->getSettings()->getInputSystemDrawOutsideWindowEnabled()) {
            this->actionEnd(this->lastHitEvent);
        }
    } else if (this->deviceClassPressed) {
        // scroll if we have an active selection
        gdouble eventX = event.relative.x;
        gdouble eventY = event.relative.y;

        GtkAdjustment* adjHorizontal = this->inputContext->getScrollHandling()->getHorizontal();
        GtkAdjustment* adjVertical = this->inputContext->getScrollHandling()->getVertical();
        double h = gtk_adjustment_get_value(adjHorizontal);
        double v = gtk_adjustment_get_value(adjVertical);
        eventX -= h;
        eventY -= v;

        GtkWidget* widget = gtk_widget_get_parent(this->inputContext->getView()->getWidget());
        gint width = gtk_widget_get_allocated_width(widget);
        gint height = gtk_widget_get_allocated_height(widget);

        new std::thread([&, eventX, eventY, width, height]() {
            int offsetX = 0, offsetY = 0;

            // TODO(fabian): make offset dependent on how big the distance between pen and view is
            if (eventX < WIDGET_SCROLL_BORDER) {
                offsetX = -10;
            }

            if (eventY < WIDGET_SCROLL_BORDER) {
                offsetY = -10;
            }

            if (eventX > width - WIDGET_SCROLL_BORDER) {
                offsetX = 10;
            }

            if (eventY > height - WIDGET_SCROLL_BORDER) {
                offsetY = 10;
            }

#ifdef DEBUG_INPUT
            g_message("Offset: X:%d\tY:%d", offsetX, offsetY);
#endif

            while (!this->penInWidget) {
                Util::execInUiThread([&]() {
                    GtkXournal* xournal = this->inputContext->getXournal();
                    xournal->layout->scrollRelative(offsetX, offsetY);
                });

                // sleep for half a second until we scroll again
                g_usleep(static_cast<gulong>(0.5 * G_USEC_PER_SEC));
            }
        });
    }
}

void PenInputHandler::actionEnterWindow(InputEvent const& event) {
    this->penInWidget = true;

    if (this->handDragging) {
        this->scrollStartPosition = event.absolute;
    }

    if (!this->inputContext->getSettings()->getInputSystemDrawOutsideWindowEnabled()) {
        // Restart input sequence if the tool is pressed and not a single-page tool
        ToolHandler* toolHandler = this->inputContext->getToolHandler();
        if (this->deviceClassPressed && !toolHandler->isSinglePageTool()) {
            this->actionStart(event);
        }
    }
}
