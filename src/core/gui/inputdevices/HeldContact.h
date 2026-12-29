/*
 * Zournal++
 *
 * Light contact of a pen while one of its buttons is held
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <optional>
#include <string>
#include <vector>

#include <glib.h>  // for guint32

#include "InputEvents.h"  // for InputEvent

namespace zournal {

/**
 * Decides when the tip of the pen uses the tool of a button that is held.
 *
 * The driver of a Huion tablet reports a contact only above a certain pressure, 230 of 8191 on an Inspiroy Dial, and the
 * contact of a light hand gets lost for a moment again and again. That is hardly visible while writing, but a pen is held
 * differently while a finger is on its button. So as long as a button is held
 *  - the tip touches the surface as soon as the tablet itself says so, and
 *  - a contact that is lost for a moment goes on.
 * A pen that only hovers never becomes a contact. Without a button all events stay as they are.
 */
class HeldContact {
public:
    /// The longest time in ms without contact. Lifting the pen between two strokes takes longer.
    static constexpr guint32 MAX_GAP = 60;

    /**
     * @param held whether a button is held that has a tool of its own
     * @param tabletTip whether the tip touches the surface according to the tablet itself, if that is known
     * @param passGaps movements without contact go on right away, for a tool that can do nothing wrong with them.
     *                 Otherwise they wait until the contact is there again, and are dropped if it is not.
     * @return the events to handle instead
     */
    std::vector<InputEvent> filter(const InputEvent& event, bool held, std::optional<bool> tabletTip, bool passGaps);

    /// The button is released, or the time is up: ends a contact that the driver does not report
    std::vector<InputEvent> finish();

    /// Everything that was going on was cancelled
    void reset();

    /// Whether the contact is lost and may come back
    bool isWaiting() const { return lost.has_value(); }

private:
    bool driverTip = false;              ///< The driver reports a contact
    bool down = false;                   ///< A contact was passed on
    std::optional<InputEvent> last;      ///< The last event with contact
    std::optional<InputEvent> lost;      ///< The first event without
    std::vector<InputEvent> withheld;  ///< Movements since then
};

/**
 * For finding out what a tablet reports: if the environment variable ZOURNAL_PEN_TRACE contains the name of a file, a line
 * for each event of a pen and a mouse is written to it.
 */
namespace PenTrace {
bool isActive();
void write(const std::string& line);
void write(const InputEvent& event, bool held, std::optional<bool> tabletTip, const std::vector<InputEvent>& result);
}  // namespace PenTrace

}  // namespace zournal
