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

#include <deque>
#include <optional>

#include <gtk/gtk.h>

#include "gui/inputdevices/InputEvents.h"  // for InputEvent
#include "util/Point.h"

#include "AbstractInputHandler.h"  // for AbstractInputHandler
#include "PenTablet.h"             // for PenPressure

class InputContext;
class PositionInputData;
class XojPageView;

enum class PressureMode { NO_PRESSURE, DEVICE_PRESSURE, INFERRED_PRESSURE };

class PenInputHandler: public AbstractInputHandler {
protected:
    /**
     * Whether the current device class has a device with button 1 in pressed state
     */
    bool deviceClassPressed = false;
    /**
     * modifier variables storing whether button 2 and 3 are pressed
     */
    bool modifier2 = false;
    bool modifier3 = false;

    /**
     * Reference to the last event
     */
    InputEvent lastEvent{};

    PressureMode pressureMode{PressureMode::NO_PRESSURE};

    /**
     * Last pressure measured or inferred.
     */
    double lastPressure{0.0};

    /// How the tablet in use turns pressure into line width
    zournal::PenPressure penPressure{};

    /**
     * Reference to the last event actually hitting a page
     */
    InputEvent lastHitEvent{};

    /**
     * Start position to reference scroll offset
     */
    xoj::util::Point<double> scrollStartPosition{0., 0.};

    /**
     * The scroll offset vector
     */
    xoj::util::Point<double> scrollOffsetVector{0., 0.};

    /**
     * Flag whether pen is within the widget
     */
    bool penInWidget = false;

    /**
     * Page a selection started at as we require this for motion updates
     */
    XojPageView* sequenceStartPage = nullptr;

    /**
     * For tap event filtering. See Preferences->Drawing Area->Action on Tool Tap
     */
    guint32 lastActionEndTimeStamp = 0U;
    guint32 lastActionStartTimeStamp = 0U;
    xoj::util::Point<double> sequenceStartPosition;
    InputEvent sequenceStartEvent{};

    // Zournal Okular-style VSync kinetic panning + continuous deferred-raster drag zoom
    struct PanSample {
        double dx = 0.0;
        double dy = 0.0;
        gint64 timeUs = 0;
    };
    double pendingScrollX = 0.0;
    double pendingScrollY = 0.0;
    double kineticVelX = 0.0;
    double kineticVelY = 0.0;
    bool kineticCoasting = false;
    bool handDragging = false;
    guint scrollTickId = 0;
    gint64 lastTickTimeUs = 0;
    std::deque<PanSample> panHistory;

    bool dragZoomActive = false;
    double dragZoomLastRootY = 0.0;
    guint32 zoomButton = 0;    ///< The button that has to stay down for the Magnifying Glass
    bool zoomPrepared = false;  ///< Stylus Button 2 is held with Space: the tip works as Magnifying Glass
    InputEvent zoomPressEvent{};

    /// Alt + click, unless the pointer moves before the button is released
    std::optional<InputEvent> syncTexPress;
    bool syncTexRefused = false;

    /// Stylus Button 2, reported as button 3, is held to draw a lasso. See handleLassoButton()
    enum class Lasso {
        NONE,     ///< Not started
        RUNNING,  ///< Follows the pen
        FINISHED  ///< The tip was lifted while the button is still held
    };
    bool lassoButtonHeld = false;
    bool lassoWaits = false;  ///< The lasso begins when the tip touches the surface or the mouse moves
    Lasso lasso = Lasso::NONE;
    InputEvent lassoPressEvent{};

public:
    explicit PenInputHandler(InputContext* inputContext);
    ~PenInputHandler() override;

    /**
     * End whatever this device is doing, without a release event. Things that move are dropped where they are.
     */
    virtual void resetTransientState() {}

    /**
     * Another device takes over. A stroke that has only just begun is removed, because it was not meant to be one: the pen
     * touched the surface a moment before its button was reported.
     */
    void interruptAction(InputEvent const& event);

    /// Whether something is drawn, dragged or held
    bool isBusy() const;
    bool isZooming() const { return this->dragZoomActive; }

    /**
     * Stylus Button 1 was pressed right after the tip has touched the surface: what has been drawn since then was meant for
     * the tool of the button. A longer stroke is not touched.
     */
    void restartWithHeldButton();

    /// The tip is already down and pans: zoom from here on
    void beginHeldDragZoom(InputEvent const& event);
    /// @return whether a zoom of the tip was ended although the tip is still down
    bool endHeldDragZoom();
    /// Use the tool from here on, as if the tip touched the surface now
    void resumeAction(InputEvent const& event);

protected:
    /**
     * State machine of Stylus Button 2: a tap switches between lasso and previous tool, a double tap is another action, and
     * while it is held the tip draws a lasso from where it touches the surface. Hovering never begins one.
     * The right button of a mouse draws a lasso as soon as the mouse moves.
     * @return whether the event was used
     */
    bool handleLassoButton(InputEvent const& event);
    /// @param copySelection drag a copy of the selection that is below the pointer
    void beginLasso(InputEvent const& event, bool copySelection = false);
    void endLasso(InputEvent const& event);

    /// Whether dragging from there moves or changes the selection
    bool isOnSelection(InputEvent const& event) const;

    /// Remove what the current input has drawn so far
    void cancelAction();
    void updateCursor(InputEvent const& event);

    /// Zoom with the button of this event
    void beginButtonDragZoom(InputEvent const& event);
    /**
     * Magnifying Glass: zoom while the tip or the left button is dragged, or the middle button of a mouse at any time.
     * It takes contact, never pressure.
     * @return whether the event was used
     */
    bool handleMagnifyingGlass(InputEvent const& event);

    /**
     * Alt + click jumps to the source of what is below the pointer
     * @return whether the event was used
     */
    bool handleSyncTexClick(InputEvent const& event);

    /// Whether what is drawn has only just begun
    bool isFreshStroke(guint32 now) const;

    /// The main button counts as pressed from now on, although its event was used for something else
    virtual void markPressed() { this->deviceClassPressed = true; }

    /// The part of resetTransientState() that all devices have in common
    void resetMagnifyingGlass();

    /**
     * Action for the start of an input
     * @param event The event triggering the action
     */
    bool actionStart(InputEvent const& event);

    /**
     * Action for motion during an input
     * @param event The event triggering the action
     */
    bool actionMotion(InputEvent const& event);

    /**
     * Action for a discrete input.
     */
    void actionPerform(InputEvent const& event);

    void actionLeaveWindow(InputEvent const& event);
    void actionEnterWindow(InputEvent const& event);

    /**
     * Action for the end of an input
     * @param event The event triggering the action
     */
    bool actionEnd(InputEvent const& event);

    /**
     * @brief Change the tool according to the InputHandler and buttons pressed
     *
     * @param event some Inputevent
     * @return true if tool was changed successfully
     * @return false if tool was not changed successfully (currently only in TouchDrawingInputHandler)
     */
    virtual bool changeTool(InputEvent const& event) = 0;

    /**
     * Do the scrolling with the hand tool (Okular-style VSync kinetic drag)
     */
    void handleScrollEvent(InputEvent const& event);
    void beginHandDrag(InputEvent const& event);
    void endHandDrag();
    void stopKineticPan();
    void ensureScrollTick();
    void stopScrollTick();
    static gboolean onScrollFrameTick(GtkWidget* widget, GdkFrameClock* clock, gpointer data);

    // Okular-style continuous middle-drag / stylus button 2 zoom
    void beginDragZoom(InputEvent const& event);
    void updateDragZoom(InputEvent const& event);
    void endDragZoom();
    static bool wrapCursorAtMonitorEdgeWin32(double& refX, double& refY, double curX, double curY,
                                             bool wrapHorizontal, bool wrapVertical);

    /**
     * Stores references to the provided event in lastEvent and lastHitEvent
     * Use this to update the references for the last event.
     * lastHitEvent will only be updated when the event did hit a page
     * @param event
     */
    void updateLastEvent(InputEvent const& event);

    /**
     * Estimate pressure based on pen speed using the previous event.
     *
     * @param pos The position of the current event
     * @param page The page the event is relative to.
     * @return The filtered pressure.
     */
    double inferPressureValue(PositionInputData const& pos, XojPageView* page);

    /**
     * @brief Apply filters (e.g. minimum pressure, pressure inference, etc.) to
     * the pressure at pos.
     *
     * @param pos The position of the current event
     * @param page The page the event is relative to
     * @return The filtered pressure.
     */
    double filterPressure(PositionInputData const& pos, XojPageView* page);

    /**
     * @brief Detects whether the current input event is to be used as a selection
     * rather than drawing
     */
    bool isCurrentTapSelection(InputEvent const& event) const;
};
