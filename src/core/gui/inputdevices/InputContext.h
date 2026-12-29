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

#include <functional>
#include <memory>  // for unique_ptr
#include <optional>
#include <set>     // for set
#include <string>  // for string

#include <gdk/gdk.h>  // for GdkEvent, GdkModifierType
#include <glib.h>     // for gulong
#include <gtk/gtk.h>  // for GtkWidget

#include "gui/inputdevices/DeviceId.h"     // for DeviceId
#include "gui/inputdevices/HeldContact.h"  // for HeldContact
#include "gui/inputdevices/InputEvents.h"  // for InputDeviceClass, InputEvent
#include "gui/widgets/XournalWidget.h"     // for GtkXournal

class GeometryToolInputHandler;
class KeyboardInputHandler;
class MouseInputHandler;
class ScrollHandling;
class Settings;
class StylusInputHandler;
class ToolHandler;
class TouchDrawingInputHandler;
class TouchInputHandler;
class XournalView;
class DeviceTestingArea;
class HandRecognition;

class InputContext final {

private:
    XournalView* view;
    ScrollHandling* scrollHandling;
    Settings* settings;

    gulong signal_id{0};
    std::unique_ptr<StylusInputHandler> stylusHandler;
    std::unique_ptr<MouseInputHandler> mouseHandler;
    std::unique_ptr<TouchDrawingInputHandler> touchDrawingHandler;
    std::unique_ptr<KeyboardInputHandler> keyboardHandler;
    std::unique_ptr<TouchInputHandler> touchHandler;
    std::unique_ptr<GeometryToolInputHandler> geometryToolInputHandler;

    /**
     * Helper class for Touch specific fixes
     */
    std::unique_ptr<HandRecognition> handRecognition;

    GtkWidget* widget = nullptr;

    std::set<std::string> knownDevices;

    struct ButtonHolder {
        InputDeviceClass deviceClass;
        DeviceId deviceId;
    };
    std::optional<ButtonHolder> buttonHolder;  ///< The device whose button 3 is held

    /// The last event of the pen tip or the left mouse button, while it is down
    std::optional<InputEvent> tipEvent;

    /// The last event that told where the pen is
    std::optional<InputEvent> penEvent;
    /// Where the mouse was when it was first moved after that, or when its right button was pressed
    std::optional<xoj::util::Point<double>> mouseStart;
    bool mouseMoved = false;  ///< The mouse is in use since then, not the pen

    /// What button 3 belongs to, although a mouse may report it for both
    enum class ButtonOrigin { UNKNOWN, PEN, MOUSE };
    ButtonOrigin buttonOrigin = ButtonOrigin::UNKNOWN;

    zournal::HeldContact heldContact;
    guint heldContactTimer = 0;

public:
    enum DeviceType {
        MOUSE,
        STYLUS,
        TOUCHSCREEN,
    };

public:
    InputContext(XournalView* view, ScrollHandling* scrollHandling);
    ~InputContext();

    /// Make an input context for testing purposes
    InputContext(Settings* settings, DeviceTestingArea& testing);

private:
    /**
     * Handle the events
     * @param event The event to handle
     * @return Whether the event was handled
     */
    bool handle(GdkEvent* event);

    /// Find out what the event means while a button of the pen is held, and handle that
    bool dispatch(InputEvent event);

    /// Hand the event over to the handler of the device
    bool process(InputEvent event);

    /// Whether a button of the pen is held that has a tool of its own
    bool isToolButtonHeld() const;

    /**
     * The driver of a pen may report its second button as the right button of a mouse, while the movements come from the pen.
     * So as long as this button is held, one device gets all events.
     * @return false if the event has to be dropped
     */
    bool redirectToButtonHolder(InputEvent& event);

    void trackTip(const InputEvent& event);

    /**
     * The driver of a pen may report its second button as a click of the mouse. Such a click happens where the cursor of the
     * mouse was left some time ago, because that does not follow the pen. This moves the event to the pen.
     * A button that is held while the pen comes near is even reported before the pen. So a press does not belong to
     * anything until the pen or the mouse moves.
     */
    void moveButtonToPen(InputEvent& event);

    /**
     * Print debug output
     */
    void printDebug(GdkEvent* event);

public:
    /**
     * Connect the input handling to the window to receive events
     *
     * If logfunction is provided, it will be called on all the received events
     */
    void connect(GtkWidget* widget, bool connectKeyboardHandler = true,
                 std::optional<std::function<void(GdkEvent*)>> logfunction = std::nullopt);

    GtkXournal* getXournal() const;
    XournalView* getView() const;
    ToolHandler* getToolHandler() const;
    Settings* getSettings() const;
    HandRecognition* getHandRecognition() const;
    ScrollHandling* getScrollHandling() const;
    void setGeometryToolInputHandler(std::unique_ptr<GeometryToolInputHandler> handler);
    GeometryToolInputHandler* getGeometryToolInputHandler() const;
    void resetGeometryToolInputHandler();

    void focusWidget();
    void resetAllTransientInputStates();
    bool isAnyInputRunning() const;
    /// Whether something is drawn, dragged or held
    bool isBusy() const;
    /// Whether the tip of the pen touches the surface, or the left mouse button is down
    bool isTipDown() const { return this->tipEvent.has_value(); }
    /// Whether button 3 is known to be the second button of a pen, or the right button of a mouse
    bool isButtonFromPen() const { return this->buttonOrigin == ButtonOrigin::PEN; }
    bool isButtonFromMouse() const { return this->buttonOrigin == ButtonOrigin::MOUSE; }

    /// To be called before the tool changes because a button of the pen is released
    void endHeldContact();

    /// See PenInputHandler
    void restartWithHeldButton();
    /// Pan <-> zoom without lifting the tip
    void beginHeldDragZoom();
    void endHeldDragZoom();
    void blockDevice(DeviceType deviceType);
    void unblockDevice(DeviceType deviceType);
    bool isBlocked(DeviceType deviceType);
};
