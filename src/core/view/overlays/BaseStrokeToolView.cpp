#include "BaseStrokeToolView.h"

#include <algorithm>
#include <cmath>

#include <cairo.h>

#include "control/themes/PdfThemeRegistry.h"
#include "model/Stroke.h"
#include "util/Range.h"
#include "view/Mask.h"
#include "view/Repaintable.h"
#include "view/overlays/OverlayView.h"

using namespace xoj::view;

static cairo_operator_t strokeCairoOperator(const Stroke& stroke) {
    if (stroke.getToolType() == StrokeTool::HIGHLIGHTER) {
        auto theme = zournal::themes::PdfThemeRegistry::getActiveScreenTheme();
        return theme.enabled ? theme.highlighterOperator() : CAIRO_OPERATOR_MULTIPLY;
    }
    return CAIRO_OPERATOR_OVER;
}

BaseStrokeToolView::BaseStrokeToolView(Repaintable* parent, const Stroke& stroke):
        ToolView(parent),
        cairoOp(strokeCairoOperator(stroke)),
        strokeColor(strokeColorWithAlpha(stroke)),
        lineStyle(stroke.getLineStyle()),
        strokeWidth(stroke.getWidth()) {}

BaseStrokeToolView::~BaseStrokeToolView() noexcept = default;

Color BaseStrokeToolView::strokeColorWithAlpha(const Stroke& s) {
    auto theme = zournal::themes::PdfThemeRegistry::getActiveScreenTheme();
    const bool highlighter = s.getToolType() == StrokeTool::HIGHLIGHTER;
    Color c = theme.adaptInkColor(s.getColor(), highlighter);
    if (highlighter) {
        uint8_t baseAlpha = s.getFill() == -1 ? 120U : static_cast<uint8_t>(s.getFill());
        if (theme.enabled && theme.isDark) {
            baseAlpha = std::min<uint8_t>(baseAlpha, 108U);
        }
        c.alpha = baseAlpha;
    } else {
        c.alpha = 255U;
    }
    return c;
}

auto BaseStrokeToolView::createMask(cairo_t* tgtcr) const -> Mask {
    const double zoom = this->parent->getZoom();
    Range visibleRange = this->parent->getVisiblePart();

    if (!visibleRange.isValid()) {
        /*
         * The user might be drawing on a page that is not visible at all:
         * e.g. https://github.com/xournalpp/xournalpp/pull/4158#issuecomment-1385954494
         */
        return Mask();
    }

    // Add a small padding, to avoid visual artefacts if scrolling right after finishing a stroke touching the visible
    // area's border
    visibleRange.addPadding(0.5 * this->strokeWidth);

    Mask mask(cairo_get_target(tgtcr), visibleRange, zoom);
    cairo_t* cr = mask.get();

    cairo_set_source_rgba(cr, 1, 1, 1, 1);
    cairo_set_operator(cr, CAIRO_OPERATOR_OVER);
    cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
    cairo_set_line_join(cr, CAIRO_LINE_JOIN_ROUND);
    return mask;
}
