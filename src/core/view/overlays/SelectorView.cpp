#include "SelectorView.h"

#include <vector>

#include "control/themes/PdfThemeRegistry.h"
#include "control/tools/Selector.h"
#include "util/Color.h"
#include "util/LoopUtil.h"
#include "util/Range.h"
#include "util/raii/CairoWrappers.h"
#include "view/Repaintable.h"

using namespace xoj::view;

SelectorView::SelectorView(const Selector* selector, Repaintable* parent, Color selectorColor):
        OverlayView(parent),
        selector(selector),
        selectorColor(zournal::themes::PdfThemeRegistry::getActiveScreenTheme().readableOnPage(selectorColor)) {
    this->registerToPool(selector->getViewPool());
}

SelectorView::~SelectorView() noexcept { this->unregisterFromPool(); }

void SelectorView::draw(cairo_t* cr) const {
    auto pts = this->selector->getBoundary();
    if (pts.size() < 3) {
        // To few points to draw
        return;
    }

    xoj::util::CairoSaveGuard saveGuard(cr);  // cairo_save

    if (this->selector->isDrawn()) {
        const double zoom = this->parent->getZoom();
        const double dots[] = {0, 2.4 * DOT_WIDTH_IN_PIXELS / zoom};
        cairo_new_path(cr);
        for (auto& p: pts) {
            cairo_line_to(cr, p.x, p.y);
        }
        Util::cairo_set_source_rgbi(cr, selectorColor, DRAWN_FILLING_OPACITY);
        cairo_fill_preserve(cr);
        cairo_set_line_cap(cr, CAIRO_LINE_CAP_ROUND);
        cairo_set_line_width(cr, DOT_WIDTH_IN_PIXELS / zoom);
        cairo_set_dash(cr, dots, 2, 0);
        Util::cairo_set_source_rgbi(cr, selectorColor);
        cairo_stroke(cr);

        // The way back to the start, if the pointer is released now
        cairo_move_to(cr, pts.back().x, pts.back().y);
        cairo_line_to(cr, pts.front().x, pts.front().y);
        Util::cairo_set_source_rgbi(cr, selectorColor, 0.4);
        cairo_stroke(cr);
        return;
    }

    // set the line always the same size on display
    cairo_set_line_width(cr, BORDER_WIDTH_IN_PIXELS / this->parent->getZoom());

    Util::cairo_set_source_rgbi(cr, selectorColor);

    cairo_new_path(cr);
    for (auto& p: pts) {
        cairo_line_to(cr, p.x, p.y);
    }
    cairo_close_path(cr);

    cairo_stroke_preserve(cr);
    Util::cairo_set_source_rgbi(cr, selectorColor, FILLING_OPACITY);
    cairo_fill(cr);
}

bool SelectorView::isViewOf(const OverlayBase* overlay) const { return overlay == this->selector; }

void SelectorView::on(SelectorView::FlagDirtyRegionRequest, Range rg) {
    rg.addPadding(this->getBorderWidth());
    this->parent->flagDirtyRegion(rg);
}

void xoj::view::SelectorView::deleteOn(xoj::view::SelectorView::DeleteViewsRequest, Range rg) {
    rg.addPadding(this->getBorderWidth());
    this->parent->deleteOverlayView(this, rg);
}

double SelectorView::getBorderWidth() const {
    return (this->selector->isDrawn() ? DOT_WIDTH_IN_PIXELS : BORDER_WIDTH_IN_PIXELS) / this->parent->getZoom();
}
