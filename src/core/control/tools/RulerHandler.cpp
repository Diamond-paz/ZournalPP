#include "RulerHandler.h"

#include <algorithm>  // for max_element

#include "control/tools/BaseShapeHandler.h"        // for BaseShapeHandler
#include "control/tools/SnapToGridInputHandler.h"  // for SnapToGridInputHan...
#include "gui/inputdevices/PositionInputData.h"    // for PositionInputData
#include "model/Point.h"                           // for Point
#include "model/Stroke.h"                          // for Stroke

class XournalView;

RulerHandler::RulerHandler(Control* control, const PageRef& page, bool likeHandwriting):
        BaseShapeHandler(control, page), likeHandwriting(likeHandwriting) {}

RulerHandler::~RulerHandler() = default;

void RulerHandler::onButtonPressEvent(const PositionInputData& pos, double zoom) {
    BaseShapeHandler::onButtonPressEvent(pos, zoom);
    this->brushWidth = this->stroke->getWidth();
    this->followPressure(pos.pressure);
}

bool RulerHandler::onMotionNotifyEvent(const PositionInputData& pos, double zoom) {
    this->followPressure(pos.pressure);
    return BaseShapeHandler::onMotionNotifyEvent(pos, zoom);
}

void RulerHandler::followPressure(double pressure) {
    if (!this->likeHandwriting || pressure == Point::NO_PRESSURE || !this->stroke->getToolType().isPressureSensitive()) {
        return;
    }
    this->pressures.push_back(pressure);
    // Without the light moments when the tip touches down and is lifted
    const double limit = 0.6 * *std::max_element(this->pressures.begin(), this->pressures.end());
    double sum = 0;
    int count = 0;
    for (double p: this->pressures) {
        if (p >= limit) {
            sum += p;
            ++count;
        }
    }
    this->stroke->setWidth(this->brushWidth * sum / count);
}

auto RulerHandler::createShape(bool isAltDown, bool isShiftDown, bool isControlDown)
        -> std::pair<std::vector<Point>, Range> {
    Point secondPoint = snappingHandler.snap(this->currPoint, this->startPoint, isAltDown);
    Range rg(this->startPoint.x, this->startPoint.y);
    rg.addPoint(secondPoint.x, secondPoint.y);
    return {{this->startPoint, secondPoint}, rg};
}
