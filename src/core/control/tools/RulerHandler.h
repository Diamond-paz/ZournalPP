/*
 * Xournal++
 *
 * Handles input of the ruler
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <vector>

#include "model/PageRef.h"  // for PageRef

#include "BaseShapeHandler.h"  // for BaseShapeHandler

class Point;
class Control;

class RulerHandler: public BaseShapeHandler {
public:
    /**
     * @param likeHandwriting The line is as wide as what the pen writes with the same pressure. Otherwise it has the full
     * width of the brush, like every shape and every line without pressure.
     */
    RulerHandler(Control* control, const PageRef& page, bool likeHandwriting = false);
    ~RulerHandler() override;

    void onButtonPressEvent(const PositionInputData& pos, double zoom) override;
    bool onMotionNotifyEvent(const PositionInputData& pos, double zoom) override;

private:
    void followPressure(double pressure);

    const bool likeHandwriting;
    double brushWidth = 0;
    std::vector<double> pressures;

    auto createShape(bool isAltDown, bool isShiftDown, bool isControlDown)
            -> std::pair<std::vector<Point>, Range> override;
};
