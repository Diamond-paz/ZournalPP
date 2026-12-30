#include "XournalView.h"

#include <algorithm>  // for max, min
#include <cmath>      // for abs, exp
#include <iterator>   // for begin
#include <memory>     // for unique_ptr, make_unique
#include <numeric>    // for iota
#include <optional>   // for optional
#include <unordered_set>
#include <utility>  // for exchange
#include <vector>   // for vector

#include <gdk/gdk.h>         // for GdkEventKey, GDK_SHIF...
#include <gdk/gdkkeysyms.h>  // for GDK_KEY_Page_Down
#include <glib-object.h>     // for g_object_ref_sink

#include "control/Control.h"                     // for Control
#include "control/PdfCache.h"                    // for PdfCache
#include "control/ScrollHandler.h"               // for ScrollHandler
#include "control/StylusHotkeyManager.h"         // for StylusHotkeyManager
#include "control/ToolHandler.h"                 // for ToolHandler
#include "control/actions/ActionDatabase.h"      // for ActionDatabase
#include "control/jobs/XournalScheduler.h"       // for XournalScheduler
#include "control/settings/MetadataManager.h"    // for MetadataManager
#include "control/settings/Settings.h"           // for Settings
#include "control/tools/CursorSelectionType.h"   // for CURSOR_SELECTION_NONE
#include "control/tools/EditSelection.h"         // for EditSelection
#include "control/zoom/ZoomControl.h"            // for ZoomControl
#include "gui/FloatingToolbox.h"
#include "gui/MainWindow.h"                      // for MainWindow
#include "gui/PdfFloatingToolbox.h"              // for PdfFloatingToolbox
#include "gui/inputdevices/DialControl.h"        // for DialControl
#include "gui/inputdevices/GeometryToolInputHandler.h"  // for GeometryToolInputHandler
#include "gui/inputdevices/HandRecognition.h"    // for HandRecognition
#include "gui/inputdevices/InputContext.h"       // for InputContext
#include "gui/scroll/ScrollHandling.h"           // for ScrollHandling
#include "gui/toolbarMenubar/ColorToolItem.h"    // for ColorToolItem
#include "gui/toolbarMenubar/ToolMenuHandler.h"  // for ToolMenuHandler
#include "gui/widgets/XournalWidget.h"           // for gtk_xournal_get_layout
#include "model/Document.h"                      // for Document
#include "model/Element.h"                       // for Element, ELEMENT_STROKE
#include "model/PageRef.h"                       // for PageRef
#include "model/Stroke.h"                        // for Stroke, StrokeTool::E...
#include "model/XojPage.h"                       // for XojPage
#include "undo/DeleteUndoAction.h"               // for DeleteUndoAction
#include "undo/UndoRedoHandler.h"                // for UndoRedoHandler
#include "util/Assert.h"                         // for xoj_assert
#include "util/Color.h"                          // for cairo_set_source_rgbi
#include "util/Point.h"                          // for Point
#include "util/Rectangle.h"                      // for Rectangle
#include "util/StartupTrace.h"                   // for mark
#include "util/Util.h"                           // for npos
#include "util/glib_casts.h"                     // for wrap_v
#include "util/gtk4_helper.h"                    // for gtk_scrolled_window_set_child
#include "util/safe_casts.h"                     // for round_cast

#include "CanvasCursor.h"     // for CanvasCursor
#include "Layout.h"           // for Layout
#include "PageView.h"         // for XojPageView
#include "RepaintHandler.h"   // for RepaintHandler
#include "XournalppCursor.h"  // for XournalppCursor

using xoj::util::Rectangle;

constexpr int REGULAR_MOVE_AMOUNT = 3;
constexpr int SMALL_MOVE_AMOUNT = 1;
constexpr int LARGE_MOVE_AMOUNT = 10;

/// Enough for all pages of the default settings if a page is as wide as a Full HD screen
constexpr double MAX_PRELOADED_BYTES = 512.0 * 1024 * 1024;

std::pair<size_t, size_t> XournalView::preloadPageBounds(size_t page, size_t maxPage) {
    const size_t preloadBefore = this->control->getSettings()->getPreloadPagesBefore();
    const size_t preloadAfter = this->control->getSettings()->getPreloadPagesAfter();
    size_t lower = page > preloadBefore ? page - preloadBefore : 0;
    size_t upper = std::min(maxPage, page + preloadAfter + 1);

    // A page is rendered as a whole, and the background of a PDF page once more on its own. With a large zoom that can
    // be hundreds of megabytes for a single page.
    const double pixelsPerUnit = getZoom() * getDpiScaleFactor();
    auto getBytes = [&](size_t i) {
        const PageRef p = this->viewPages[i]->getPage();
        const double picture = p->getWidth() * p->getHeight() * pixelsPerUnit * pixelsPerUnit * 4;
        return p->getBackgroundType().isPdfPage() ? 2 * picture : picture;
    };
    double bytes = 0;
    for (size_t i = lower; i < upper; ++i) {
        bytes += getBytes(i);
    }
    // Leave out the pages that are farthest away, but never the next and the previous one
    while (bytes > MAX_PRELOADED_BYTES && (lower + 1 < page || page + 2 < upper)) {
        if (page + 2 >= upper || page - lower >= upper - 1 - page) {
            bytes -= getBytes(lower++);
        } else {
            bytes -= getBytes(--upper);
        }
    }
    return {lower, upper};
}

XournalView::XournalView(GtkWidget* parent, Control* control, ScrollHandling* scrollHandling):
        scrollHandling(scrollHandling), control(control) {
    Document* doc = control->getDocument();
    doc->lock_shared();
    if (doc->getPdfPageCount() != 0) {
        this->cache = std::make_unique<PdfCache>(doc->getPdfDocument(), control->getSettings());
    }
    doc->unlock_shared();

    registerListener(control);

    InputContext* inputContext = new InputContext(this, scrollHandling);
    this->widget = gtk_xournal_new(this, inputContext);
    g_object_ref_sink(this->widget);  // take ownership without increasing the ref count

    this->dialControl = std::make_unique<zournal::DialControl>(this);
    this->canvasCursor = std::make_unique<CanvasCursor>(this->widget, scrollHandling->getHorizontal(),
                                                        scrollHandling->getVertical());

    gtk_container_add(GTK_CONTAINER(parent), this->widget);
    gtk_widget_show(this->widget);


    g_signal_connect(getWidget(), "realize", G_CALLBACK(+[](GtkWidget* widget, gpointer) {
                         // Disable event compression
                         if (gtk_widget_get_realized(widget)) {
                             gdk_window_set_event_compression(gtk_widget_get_window(widget), false);
                         } else {
                             g_warning("could not disable event compression");
                         }
                     }),
                     nullptr);

    this->repaintHandler = std::make_unique<RepaintHandler>(this);

    control->getZoomControl()->addZoomListener(this);

    gtk_widget_set_can_default(this->widget, true);
    gtk_widget_grab_default(this->widget);

    gtk_widget_grab_focus(this->widget);

    this->cleanupTimeout = g_timeout_add_seconds(5, xoj::util::wrap_v<clearMemoryTimer>, this);
}

XournalView::~XournalView() {
    stopSmoothScroll();
    zournal::win32::installDial(nullptr, nullptr);
    this->dialControl.reset();
    g_source_remove(this->cleanupTimeout);
    if (this->heldFrameTimeout) {
        g_source_remove(this->heldFrameTimeout);
    }

    this->canvasCursor.reset();
    gtk_widget_destroy(this->widget);
    this->widget = nullptr;
}


auto XournalView::clearMemoryTimer(XournalView* widget) -> gboolean {
    widget->cleanupBufferCache();
    widget->preloadPages();  // Another zoom can leave room for more of them
    return G_SOURCE_CONTINUE;
}

auto XournalView::cleanupBufferCache() -> void {
    const auto& [pagesLower, pagesUpper] = this->preloadPageBounds(this->currentPage, this->viewPages.size());
    xoj_assert(pagesLower <= pagesUpper);

    std::unordered_set<size_t> retainedPdfPages;
    std::unordered_set<const XojPageView*> retainedPages;

    for (size_t i = 0; i < this->viewPages.size(); i++) {
        auto&& page = this->viewPages[i];
        const bool isPreload = pagesLower <= i && i < pagesUpper;
        const bool shouldRetain = isPreload || page->isVisible();

        if (shouldRetain) {
            retainedPages.insert(page.get());
            const size_t pdfPageNo = page->getPage()->getPdfPageNr();
            if (pdfPageNo != npos) {
                retainedPdfPages.insert(pdfPageNo);
            }
            continue;
        } else if (page->hasBuffer()) {
            page->deleteViewBuffer();
        }
    }

    if (this->cache) {
        this->cache->evictAllExcept(retainedPdfPages);
    }

    // Rendering all the pages that were only passed by would delay the one that is on the screen now. If one of them is
    // shown again, it is rendered then.
    this->control->getScheduler()->removeRenderJobsExcept(retainedPages);
}

void XournalView::preloadPages() {
    const auto [pagesLower, pagesUpper] = preloadPageBounds(this->currentPage, this->viewPages.size());
    xoj_assert(pagesLower <= pagesUpper);
    std::vector<size_t> pages(pagesUpper - pagesLower);
    std::iota(pages.begin(), pages.end(), pagesLower);
    // They are rendered in this order: the current page, the next one, the previous one and so on
    std::ranges::sort(pages, {}, [current = this->currentPage](size_t i) {
        return i >= current ? 2 * (i - current) : 2 * (current - i) + 1;
    });
    for (size_t i: pages) {
        if (!this->viewPages[i]->hasBuffer()) {
            this->viewPages[i]->rerenderPage();
        }
    }

    // Some may have been waiting already, when another page was the current one
    std::unordered_set<const XojPageView*> pagesOnScreen;
    for (const auto& page: this->viewPages) {
        if (page->isVisible()) {
            pagesOnScreen.insert(page.get());
        }
    }
    this->control->getScheduler()->renderFirst(pagesOnScreen);
}

auto XournalView::getCurrentPage() const -> size_t { return currentPage; }

const int scrollKeySize = 30;

auto XournalView::getPageForKeys() const -> XojPageView* {
    // Text that is being written gets the keys, even if most of the window shows another page by now
    for (auto&& page: this->viewPages) {
        if (page->getTextEditor()) {
            return page.get();
        }
    }
    const size_t p = getCurrentPage();
    return p < this->viewPages.size() ? this->viewPages[p].get() : nullptr;
}

auto XournalView::onKeyPressEvent(const KeyEvent& event) -> bool {
    if (auto* v = getPageForKeys(); v && v->onKeyPressEvent(event)) {
        return true;
    }

    auto keyval = event.keyval;
    auto state = event.state;
    if (getTextEditor() && !(state & (GDK_CONTROL_MASK | GDK_MOD1_MASK))) {
        if (const auto c = gdk_keyval_to_unicode(keyval); c && !g_unichar_iscntrl(c)) {
            // While text is being written a character is never a shortcut, even if the text could not use it
            return true;
        }
    }
    if (auto* tool = getControl()->getWindow()->getPdfToolbox(); tool->hasSelection()) {
        if ((keyval == GDK_KEY_c && state == GDK_CONTROL_MASK) || keyval == GDK_KEY_Copy) {
            // Shortcut to get selected PDF text.
            tool->copyTextToClipboard();
            return true;
        }
    }

    if (auto* selection = getSelection(); selection) {
        if (keyval == GDK_KEY_Escape) {
            clearSelection();
            return true;
        }

        int d = REGULAR_MOVE_AMOUNT;
        if (state == GDK_MOD1_MASK) {
            d = SMALL_MOVE_AMOUNT;
        } else if (state == GDK_SHIFT_MASK) {
            d = LARGE_MOVE_AMOUNT;
        }

        int xdir = 0;
        int ydir = 0;
        if (keyval == GDK_KEY_Left) {
            xdir = -1;
        } else if (keyval == GDK_KEY_Up) {
            ydir = -1;
        } else if (keyval == GDK_KEY_Right) {
            xdir = 1;
        } else if (keyval == GDK_KEY_Down) {
            ydir = 1;
        }
        if (xdir != 0 || ydir != 0) {
            selection->moveSelection(d * xdir, d * ydir, /*addMoveUndo=*/true);
            selection->ensureWithinVisibleArea();
            return true;
        }
    }

    if (keyval == GDK_KEY_Escape) {
        // Whatever is going on ends first. If there is nothing, the window leaves the full screen.
        auto* input = GTK_XOURNAL(widget)->input;
        bool used = this->eyeglassModeActive || this->spaceTempHandActive || this->eKeyHeld || input->isBusy();
        if (this->eyeglassModeActive) {
            this->zKeyHeld = false;
            this->setEyeglassMode(false, true);
        }
        input->resetAllTransientInputStates();

        auto* window = control->getWindow();
        if (auto* pdfToolbox = window->getPdfToolbox(); pdfToolbox->hasSelection() || !pdfToolbox->isHidden()) {
            pdfToolbox->userCancelSelection();
            for (auto&& page: this->viewPages) {
                page->repaintPage();
            }
            used = true;
        }
        if (auto* toolbox = window->getFloatingToolbox(); toolbox->isVisible()) {
            toolbox->hide();
            used = true;
        }
        if (used) {
            return true;
        }
    }

    if (auto* geom = GTK_XOURNAL(widget)->input->getGeometryToolInputHandler(); geom && geom->keyPressed(event)) {
        return true;
    }

    // Spacebar (plain or Shift+Space): 0 ms temporary Hand on hold; short tap (<220ms without pan/zoom) scrolls!
    if ((state == 0 || state == GDK_SHIFT_MASK) && keyval == GDK_KEY_space) {
        if (!this->spaceTempHandActive) {
            this->spaceTempHandActive = true;
            this->spaceUsedForPanOrZoom = false;
            this->spaceShiftAtDown = (state & GDK_SHIFT_MASK) != 0;
            this->spaceDownTimeUs = g_get_monotonic_time();
            this->spacePrevEyeglass = this->eyeglassModeActive;
            this->spacePrevTool = control->getToolHandler()->getToolType();
            if (this->spacePrevTool != TOOL_HAND) {
                control->getStylusHotkeyManager()->selectTemporarily(TOOL_HAND);
            } else {
                this->getCursor()->updateCursor();
            }
        }
        return true;
    }

    if (!state) {
        if (keyval == GDK_KEY_BackSpace && !getSelection()) {
            const double vh = control->getZoomControl()->getVisibleRect().height;
            this->smoothScrollBy(0.0, -std::max(100.0, vh * 0.42), 0.026);
            return true;
        }
        if (keyval == GDK_KEY_p || keyval == GDK_KEY_P) {
            control->setToolDrawingType(DRAWING_TYPE_DEFAULT);
            control->selectTool(TOOL_PEN);
            control->getWindow()->focusLeftToolbarForKeyboard();
            return true;
        }
        if (keyval == GDK_KEY_e || keyval == GDK_KEY_E) {
            if (!this->eKeyHeld) {
                this->eKeyHeld = true;
                this->stylusButton1Down(2, {0.0, 0.0}, "Keyboard / Stylus Button 1 (E)", GDK_SOURCE_KEYBOARD,
                                        event.sourceEvent ? gdk_event_get_time(event.sourceEvent) : GDK_CURRENT_TIME);
            }
            return true;
        }
        if (keyval == GDK_KEY_l || keyval == GDK_KEY_L) {
            control->selectTool(TOOL_HIGHLIGHTER);
            control->getWindow()->focusLeftToolbarForKeyboard();
            return true;
        }
        if (keyval == GDK_KEY_s || keyval == GDK_KEY_S) {
            // As with a tap on Stylus Button 2. A key that is held is reported again and again.
            if (!this->sKeyHeld) {
                this->sKeyHeld = true;
                control->getStylusHotkeyManager()->toggleSelection();
                this->requestFocus();
            }
            return true;
        }
        if (keyval == GDK_KEY_h || keyval == GDK_KEY_H) {
            control->selectTool(TOOL_HAND);
            this->requestFocus();
            return true;
        }
        if (keyval == GDK_KEY_z || keyval == GDK_KEY_Z) {
            // Hold Z activates eyeglass/zoom tool and returns to previous tool on release
            if (!this->zKeyHeld) {
                this->zKeyHeld = true;
                this->setEyeglassMode(true, false);
            }
            return true;
        }
        if (keyval == GDK_KEY_g || keyval == GDK_KEY_G) {
            control->togglePdfGridOverlay();
            return true;
        }
        if (keyval == GDK_KEY_w || keyval == GDK_KEY_W) {
            control->getZoomControl()->toggleFitWidthOrPage();
            return true;
        }
        if (keyval == GDK_KEY_t || keyval == GDK_KEY_T) {
            control->cycleQuickPdfTheme();
            return true;
        }
        if (keyval == GDK_KEY_c || keyval == GDK_KEY_C) {
            control->cycleInkSlots();
            return true;
        }
        if (keyval == GDK_KEY_b || keyval == GDK_KEY_B) {
            control->cycleToolSize();
            return true;
        }
        if (keyval == GDK_KEY_x || keyval == GDK_KEY_X) {
            control->getActionDatabase()->fireActivateAction(Action::SHOW_SIDEBAR);
            return true;
        }
        if (keyval == GDK_KEY_Page_Down || keyval == GDK_KEY_KP_Page_Down) {
            if (control->getSettings()->isPresentationMode()) {
                control->getScrollHandler()->goToNextPage();
            } else {
                const double vh = control->getZoomControl()->getVisibleRect().height;
                this->smoothScrollBy(0.0, std::max(120.0, vh * 0.68), 0.028);
            }
            return true;
        }
        if (keyval == GDK_KEY_Page_Up || keyval == GDK_KEY_KP_Page_Up) {
            if (control->getSettings()->isPresentationMode()) {
                control->getScrollHandler()->goToPreviousPage();
            } else {
                const double vh = control->getZoomControl()->getVisibleRect().height;
                this->smoothScrollBy(0.0, -std::max(120.0, vh * 0.68), 0.028);
            }
            return true;
        }
    }

    // Numeric keypad always navigates by page
    if (keyval == GDK_KEY_KP_Up) {
        this->pageRelativeXY(0, -1);
        return true;
    }

    if (keyval == GDK_KEY_KP_Down) {
        this->pageRelativeXY(0, 1);
        return true;
    }

    if (keyval == GDK_KEY_KP_Left) {
        this->pageRelativeXY(-1, 0);
        return true;
    }

    if (keyval == GDK_KEY_KP_Right) {
        this->pageRelativeXY(1, 0);
        return true;
    }


    if (keyval == GDK_KEY_Up || keyval == GDK_KEY_k || keyval == GDK_KEY_K) {
        if (control->getSettings()->isPresentationMode()) {
            control->getScrollHandler()->goToPreviousPage();
            return true;
        }

        if (state == GDK_SHIFT_MASK) {
            this->pageRelativeXY(0, -1);
            return true;
        }
        if (!state) {
            this->smoothScrollBy(0.0, -85.0, 0.026);
            return true;
        }
    }

    if (keyval == GDK_KEY_Down || keyval == GDK_KEY_j || keyval == GDK_KEY_J) {
        if (control->getSettings()->isPresentationMode()) {
            control->getScrollHandler()->goToNextPage();
            return true;
        }

        if (state == GDK_SHIFT_MASK) {
            this->pageRelativeXY(0, 1);
            return true;
        }
        if (!state) {
            this->smoothScrollBy(0.0, 85.0, 0.026);
            return true;
        }
    }

    if (keyval == GDK_KEY_Left) {
        if (state == GDK_SHIFT_MASK) {
            this->pageRelativeXY(-1, 0);
            return true;
        }
        if (!state) {
            control->getScrollHandler()->goToPreviousPage();
            return true;
        }
    }

    if (keyval == GDK_KEY_Right) {
        if (state == GDK_SHIFT_MASK) {
            this->pageRelativeXY(1, 0);
            return true;
        }

        if (!state) {
            control->getScrollHandler()->goToNextPage();
            return true;
        }
    }

    if (keyval == GDK_KEY_End || keyval == GDK_KEY_KP_End) {
        control->getScrollHandler()->goToLastPage();
        return true;
    }

    if (keyval == GDK_KEY_Home || keyval == GDK_KEY_KP_Home) {
        control->getScrollHandler()->goToFirstPage();
        return true;
    }

    // 1 to 4 select one of the four ink colors
    if (const auto& slots = control->getInkSlotColors();
        !state && keyval >= GDK_KEY_1 && keyval < GDK_KEY_1 + slots.size()) {
        if (auto* db = control->getActionDatabase(); db->isActionEnabled(Action::TOOL_COLOR)) {
            db->fireChangeActionState(Action::TOOL_COLOR, slots[keyval - GDK_KEY_1]);
        }
        return true;
    }
    return false;
}

auto XournalView::getRepaintHandler() const -> RepaintHandler* { return this->repaintHandler.get(); }

auto XournalView::onKeyReleaseEvent(const KeyEvent& event) -> bool {
    if (auto* v = getPageForKeys(); v && v->onKeyReleaseEvent(event)) {
        return true;
    }

    if (event.keyval == GDK_KEY_space && this->spaceTempHandActive) {
        const gint64 heldMs = (g_get_monotonic_time() - this->spaceDownTimeUs) / 1000;
        const bool wasTap = !this->spaceUsedForPanOrZoom && heldMs < 220;
        const bool shiftHeld = this->spaceShiftAtDown;
        const bool restoreEyeglass = this->spacePrevEyeglass || this->zKeyHeld;
        const ToolType prevTool = this->spacePrevTool;

        this->spaceTempHandActive = false;
        this->spaceUsedForPanOrZoom = false;
        this->spacePrevEyeglass = false;
        if (this->spaceBtnZoomActive) {
            this->spaceBtnZoomActive = false;
        }
        control->getStylusHotkeyManager()->selectTemporarily(prevTool);
        if (restoreEyeglass) {
            this->eyeglassModeActive = true;
        }
        this->getCursor()->updateCursor();
        if (wasTap) {
            const double vh = control->getZoomControl()->getVisibleRect().height;
            const double delta = std::max(100.0, vh * 0.42);
            this->smoothScrollBy(0.0, shiftHeld ? -delta : delta, 0.026);
        }
        return true;
    }

    if ((event.keyval == GDK_KEY_z || event.keyval == GDK_KEY_Z) && this->zKeyHeld) {
        this->zKeyHeld = false;
        if (this->eyeglassModeActive) {
            if (this->spaceTempHandActive) {
                this->spacePrevEyeglass = false;
                this->eyeglassModeActive = false;
            } else {
                this->setEyeglassMode(false, true);
            }
        }
        return true;
    }

    if ((event.keyval == GDK_KEY_s || event.keyval == GDK_KEY_S) && this->sKeyHeld) {
        this->sKeyHeld = false;
        return true;
    }

    if ((event.keyval == GDK_KEY_e || event.keyval == GDK_KEY_E) && this->eKeyHeld) {
        this->eKeyHeld = false;
        this->stylusButton1Up(event.sourceEvent ? gdk_event_get_time(event.sourceEvent) : GDK_CURRENT_TIME);
        return true;
    }

    return false;
}

void XournalView::stylusButton1Down(guint32 rawButton, xoj::util::Point<double> pos, const std::string& device,
                                    GdkInputSource source, guint32 time) {
    using namespace zournal;
    auto* shm = control->getStylusHotkeyManager();
    auto* input = GTK_XOURNAL(widget)->input;
    const bool hand = this->spaceTempHandActive || control->getToolHandler()->getToolType() == TOOL_HAND;
    PenTrace::write("Button 1 pressed");

    if (hand && !shm->isCaptureActive() && shm->getAction(StylusTrigger::SPACE_BTN1) == StylusAction::DRAG_ZOOM) {
        this->spaceBtnZoomActive = true;
        this->button1DownTimeUs = g_get_monotonic_time();
        this->button1Zoomed = false;
        if (this->spaceTempHandActive) {
            this->spaceUsedForPanOrZoom = true;
        }
        input->beginHeldDragZoom();
        this->getCursor()->updateCursor();
        return;
    }
    shm->onButtonDown(LogicalStylusButton::BTN1, rawButton, pos.x, pos.y, this->spaceTempHandActive, device, source, "",
                      time);
    input->restartWithHeldButton();
}

void XournalView::stylusButton1Up(guint32 time) {
    using namespace zournal;
    PenTrace::write("Button 1 released");
    GTK_XOURNAL(widget)->input->endHeldContact();
    auto* shm = control->getStylusHotkeyManager();
    if (!this->spaceBtnZoomActive) {
        shm->onButtonUp(LogicalStylusButton::BTN1, time);
        return;
    }
    this->spaceBtnZoomActive = false;
    GTK_XOURNAL(widget)->input->endHeldDragZoom();
    this->getCursor()->updateCursor();

    // Pressed only for a moment: what a tap does with every other tool
    const gint64 heldMs = (g_get_monotonic_time() - this->button1DownTimeUs) / 1000;
    if (!this->spaceTempHandActive && !this->button1Zoomed && heldMs < shm->getHoldMs()) {
        shm->onButtonDown(LogicalStylusButton::BTN1, 2, 0.0, 0.0, false, shm->getLiveState().deviceName, GDK_SOURCE_PEN,
                          "");
        shm->onButtonUp(LogicalStylusButton::BTN1);
    }
}

void XournalView::resetTransientToolStates() {
    this->eKeyHeld = false;
    this->sKeyHeld = false;
    this->spaceBtnZoomActive = false;

    if (this->spaceTempHandActive) {
        const ToolType prevTool = this->spacePrevTool;
        const bool prevEye = this->spacePrevEyeglass;
        this->spaceTempHandActive = false;
        this->spaceUsedForPanOrZoom = false;
        this->spacePrevEyeglass = false;
        if (control && control->getToolHandler() && control->getToolHandler()->getToolType() != prevTool) {
            control->getStylusHotkeyManager()->selectTemporarily(prevTool);
        }
        this->eyeglassModeActive = prevEye;
    }

    if (this->zKeyHeld) {
        this->zKeyHeld = false;
        if (this->eyeglassModeActive) {
            this->setEyeglassMode(false, true);
        }
    }

    if (control && control->getStylusHotkeyManager()) {
        control->getStylusHotkeyManager()->cancelAllHolds();
    }
    if (auto* cursor = this->getCursor()) {
        cursor->setMouseDown(false);
        cursor->setInvisible(false);
        cursor->updateCursor();
    }
}

void XournalView::smoothScrollBy(double dx, double dy, double tauSec) {
    if (dy != 0.0 && this->smoothRemY != 0.0 && ((dy > 0.0) != (this->smoothRemY > 0.0))) {
        this->smoothRemY = 0.0;
    }
    if (dx != 0.0 && this->smoothRemX != 0.0 && ((dx > 0.0) != (this->smoothRemX > 0.0))) {
        this->smoothRemX = 0.0;
    }
    this->smoothRemX += dx;
    this->smoothRemY += dy;
    this->smoothTauSec = std::max(0.010, tauSec);
    if (this->smoothTickId == 0 && this->widget) {
        this->smoothLastTickUs = g_get_monotonic_time();
        this->smoothTickId = gtk_widget_add_tick_callback(this->widget, &XournalView::onSmoothScrollTick, this, nullptr);
    }
}

void XournalView::stopSmoothScroll() {
    if (this->dialControl) {
        this->dialControl->stop();
    }
    this->smoothRemX = 0.0;
    this->smoothRemY = 0.0;
    if (this->smoothTickId != 0) {
        if (this->widget) {
            gtk_widget_remove_tick_callback(this->widget, this->smoothTickId);
        }
        this->smoothTickId = 0;
    }
}

gboolean XournalView::onSmoothScrollTick(GtkWidget*, GdkFrameClock*, gpointer data) {
    auto* self = static_cast<XournalView*>(data);
    if (!self || !self->scrollHandling) {
        if (self) {
            self->smoothTickId = 0;
        }
        return G_SOURCE_REMOVE;
    }

    const gint64 nowUs = g_get_monotonic_time();
    const double dt = std::clamp(static_cast<double>(nowUs - self->smoothLastTickUs) / 1e6, 0.001, 0.045);
    self->smoothLastTickUs = nowUs;

    const double alpha = 1.0 - std::exp(-dt / self->smoothTauSec);
    const double moveX = std::abs(self->smoothRemX) < 1.0 ? self->smoothRemX : self->smoothRemX * alpha;
    const double moveY = std::abs(self->smoothRemY) < 1.0 ? self->smoothRemY : self->smoothRemY * alpha;

    const double prevH = gtk_adjustment_get_value(self->scrollHandling->getHorizontal());
    const double prevV = gtk_adjustment_get_value(self->scrollHandling->getVertical());

    self->getLayout()->scrollRelative(moveX, moveY);

    const double newH = gtk_adjustment_get_value(self->scrollHandling->getHorizontal());
    const double newV = gtk_adjustment_get_value(self->scrollHandling->getVertical());

    if (std::abs(newH - prevH) < 0.01 && std::abs(moveX) > 0.25) {
        self->smoothRemX = 0.0;
    } else {
        self->smoothRemX -= moveX;
    }
    if (std::abs(newV - prevV) < 0.01 && std::abs(moveY) > 0.25) {
        self->smoothRemY = 0.0;
    } else {
        self->smoothRemY -= moveY;
    }

    if (std::abs(self->smoothRemX) < 0.6 && std::abs(self->smoothRemY) < 0.6) {
        self->smoothRemX = 0.0;
        self->smoothRemY = 0.0;
        self->smoothTickId = 0;
        return G_SOURCE_REMOVE;
    }
    return G_SOURCE_CONTINUE;
}

bool XournalView::isSpaceHeld() const { return this->spaceTempHandActive; }

bool XournalView::isSpaceBtnZoomActive() const { return this->spaceBtnZoomActive; }

bool XournalView::isEyeglassModeActive() const { return this->eyeglassModeActive; }

void XournalView::setSpaceBtnZoomActive(bool active) {
    this->spaceBtnZoomActive = active;
    this->getCursor()->updateCursor();
}

bool XournalView::isMagnifyingGlassActive() const {
    return this->spaceBtnZoomActive || (this->eyeglassModeActive && !this->spaceTempHandActive);
}

bool XournalView::isNavigating() const {
    return this->spaceTempHandActive || this->isMagnifyingGlassActive() ||
           control->getToolHandler()->getToolType() == TOOL_HAND;
}

void XournalView::setEyeglassMode(bool active, bool restorePrev) {
    if (this->eyeglassModeActive == active) {
        return;
    }
    if (active) {
        this->eyeglassPrevTool = control->getToolHandler()->getToolType();
        this->eyeglassModeActive = true;
    } else {
        this->eyeglassModeActive = false;
        if (restorePrev && this->eyeglassPrevTool != TOOL_NONE) {
            control->getToolHandler()->selectTool(this->eyeglassPrevTool);
            control->getToolHandler()->fireToolChanged();
        }
    }
    this->getCursor()->updateCursor();
    this->requestFocus();
}

void XournalView::notifySpacePanOrZoomUsed() {
    this->button1Zoomed = true;
    if (this->spaceTempHandActive) {
        this->spaceUsedForPanOrZoom = true;
    }
}

void XournalView::rememberNonEraserTool(ToolType tool) {
    if (tool != TOOL_ERASER && tool != TOOL_NONE) {
        this->lastNonEraserTool = tool;
    }
}

ToolType XournalView::getLastNonEraserTool() const { return this->lastNonEraserTool; }

void XournalView::rememberNonSelectTool(ToolType tool) {
    if (!isSelectToolType(tool) && tool != TOOL_NONE) {
        this->lastNonSelectTool = tool;
    }
}

ToolType XournalView::getLastNonSelectTool() const { return this->lastNonSelectTool; }

void XournalView::onExternalToolSelected(ToolType tool) {
    // Do NOT wipe out eyeglass mode when Spacebar temporarily switches to Hand!
    if (this->eyeglassModeActive && !this->spaceTempHandActive) {
        this->eyeglassModeActive = false;
        this->zKeyHeld = false;
        this->getCursor()->updateCursor();
    }
    if (!this->spaceTempHandActive) {
        rememberNonEraserTool(tool);
        rememberNonSelectTool(tool);
    }
}

void XournalView::onSettingsChanged() {
    if (this->cache) {
        this->cache->updateSettings(control->getSettings());
    }
}

// send the focus back to the appropriate widget
void XournalView::requestFocus() { gtk_widget_grab_focus(this->widget); }

auto XournalView::searchTextOnPage(const std::string& text, size_t pageNumber, size_t index, size_t* occurrences,
                                   XojPdfRectangle* matchRect) -> bool {
    if (pageNumber == npos || pageNumber >= this->viewPages.size()) {
        return false;
    }
    auto& v = this->viewPages[pageNumber];

    return v->searchTextOnPage(text, index, occurrences, matchRect);
}

void XournalView::forceUpdatePagenumbers() {
    size_t p = this->currentPage;
    this->currentPage = npos;

    control->firePageSelected(p);
}

auto XournalView::getViewFor(size_t pageNr) const -> XojPageView* {
    if (pageNr == npos || pageNr >= this->viewPages.size()) {
        return nullptr;
    }
    return this->viewPages[pageNr].get();
}

void XournalView::pageSelected(size_t page) {
    if (this->currentPage == page && this->lastSelectedPage == page) {
        return;
    }

    control->getWindow()->getPdfToolbox()->userCancelSelection();

    if (this->lastSelectedPage != npos && this->lastSelectedPage < this->viewPages.size()) {
        this->viewPages[this->lastSelectedPage]->setSelected(false);
    }

    endTextAllPages();

    this->currentPage = page;

    size_t pdfPage = npos;

    if (page != npos && page < viewPages.size()) {
        auto& vp = viewPages[page];
        vp->setSelected(true);
        lastSelectedPage = page;
        pdfPage = vp->getPage()->getPdfPageNr();
    }

    control->updatePageNumbers(currentPage, pdfPage);

    control->updateBackgroundSizeButton();
    control->updatePageActions();

    if (control->getSettings()->isEagerPageCleanup()) {
        this->cleanupBufferCache();
    }

    // Load surrounding pages if they are not
    preloadPages();
}

auto XournalView::getControl() const -> Control* { return control; }

void XournalView::scrollTo(size_t pageNo, XojPdfRectangle rect) {
    double zoom = getZoom();
    if (pageNo >= this->viewPages.size()) {
        return;
    }

    auto& v = this->viewPages[pageNo];

    // Make sure it is visible
    Layout* layout = this->getLayout();

    int x = v->getX() + round_cast<int>(rect.x1 * zoom);
    int y = v->getY() + round_cast<int>(rect.y1 * zoom);
    int width;
    int height;
    if (rect.x2 == -1 || rect.y2 == -1) {
        width = v->getDisplayWidth();
        height = v->getDisplayHeight();
    } else {
        width = round_cast<int>((rect.x2 - rect.x1) * zoom);
        height = round_cast<int>((rect.y2 - rect.y1) * zoom);
    }

    layout->ensureRectIsVisible(x, y, width, height);

    // Select the page
    control->firePageSelected(pageNo);
}


void XournalView::scrollToPlace(size_t pageNo, double x, double y) {
    if (pageNo >= this->viewPages.size()) {
        return;
    }
    stopSmoothScroll();
    if (control->getSettings()->isPresentationMode()) {
        scrollTo(pageNo);  // It shows one whole page at a time
        return;
    }
    const double zoom = getZoom();
    const auto& page = this->viewPages[pageNo];
    const Rectangle visible = getLayout()->getVisibleRect();
    const double left = page->getX() + x * zoom;
    const double top = page->getY() + y * zoom;
    const bool inside = left > visible.x + 10 && left < visible.x + visible.width - 10;
    getLayout()->scrollAbs(inside ? visible.x : left - 0.25 * visible.width, top - 0.4 * visible.height);
    control->firePageSelected(pageNo);
}

void XournalView::pageRelativeXY(int offCol, int offRow) {
    size_t currPage = getCurrentPage();

    XojPageView* view = getViewFor(currPage);
    int row = view->getMappedRow();
    int col = view->getMappedCol();

    Layout* layout = this->getLayout();
    auto optionalPageIndex = layout->getPageIndexAtGridMap(as_unsigned(row + offRow), as_unsigned(col + offCol));
    if (optionalPageIndex) {
        this->scrollTo(*optionalPageIndex);
    }
}


void XournalView::endTextAllPages(XojPageView* except) const {
    for (auto& v: this->viewPages) {
        if (except != v.get()) {
            v->endText();
        }
    }
}

void XournalView::endSplineAllPages() const {
    for (auto& v: this->viewPages) {
        v->endSpline();
    }
}

void XournalView::layerChanged(size_t page) {
    if (page != npos && page < this->viewPages.size()) {
        this->viewPages[page]->rerenderPage();
    }
}

void XournalView::getPasteTarget(double& x, double& y) const {
    size_t pageNo = getCurrentPage();
    if (pageNo == npos) {
        return;
    }

    Rectangle<double>* rect = getVisibleRect(pageNo);

    if (rect) {
        x = rect->x + rect->width / 2;
        y = rect->y + rect->height / 2;
        delete rect;
    }
}

/**
 * Return the rectangle which is visible on screen, in document cooordinates
 *
 * Or nullptr if the page is not visible
 */
auto XournalView::getVisibleRect(size_t page) const -> Rectangle<double>* {
    if (page == npos || page >= this->viewPages.size()) {
        return nullptr;
    }
    auto& p = this->viewPages[page];

    return getVisibleRect(p.get());
}

auto XournalView::getVisibleRect(const XojPageView* redrawable) const -> Rectangle<double>* {
    return gtk_xournal_get_visible_area(this->widget, redrawable);
}

void XournalView::recreatePdfCache() {
    this->cache.reset();

    Document* doc = control->getDocument();
    doc->lock_shared();
    if (doc->getPdfPageCount() != 0) {
        this->cache = std::make_unique<PdfCache>(doc->getPdfDocument(), control->getSettings());
    }
    doc->unlock_shared();
}

/**
 * @return Helper class for Touch specific fixes
 */
auto XournalView::getHandRecognition() const -> HandRecognition* {
    return GTK_XOURNAL(widget)->input->getHandRecognition();
}

/**
 * @return Scrollbars
 */
auto XournalView::getScrollHandling() const -> ScrollHandling* { return scrollHandling; }

auto XournalView::getWidget() const -> GtkWidget* { return widget; }

void XournalView::ensureRectIsVisible(int x, int y, int width, int height) {
    Layout* layout = this->getLayout();
    layout->ensureRectIsVisible(x, y, width, height);
}

void XournalView::zoomChanged() {

    size_t currentPage = this->getCurrentPage();
    XojPageView* view = getViewFor(currentPage);

    ZoomControl* zoom = control->getZoomControl();

    if (!view) {
        return;
    }

    layoutPages();

    if (zoom->isZoomPresentationMode()) {
        scrollTo(currentPage);
    } else if (zoom->isZoomSequenceActive()) {
        auto pos = zoom->getScrollPositionAfterZoom();
        Layout* layout = this->getLayout();
        layout->scrollAbs(pos.x, pos.y);
    }

    // Updates the Eraser's cursor icon in order to make it as big as the erasing area
    control->getCursor()->updateCursor();

    // if we changed the zoom of the page, we should hide the pdf floating toolbox
    // and if user clicked the selection again, the floating toolbox shows again
    control->getWindow()->getPdfToolbox()->hide();

    this->control->getScheduler()->blockRerenderZoom();
}

void XournalView::pageSizeChanged(size_t page) {
    layoutPages();
    if (page != npos && page < this->viewPages.size()) {
        this->viewPages[page]->rerenderPage(/* sizeChanged */ true);
    }
}

void XournalView::pageChanged(size_t page) {
    if (page != npos && page < this->viewPages.size()) {
        this->viewPages[page]->rerenderPage();
    }
}

void XournalView::pageDeleted(size_t page) {
    const size_t currentPageNo = control->getCurrentPageNo();

    viewPages.erase(begin(viewPages) + static_cast<long>(page));

    layoutPages();

    if (currentPageNo > page) {
        control->getScrollHandler()->scrollToPage(currentPageNo - 1);
    } else {
        control->getScrollHandler()->scrollToPage(currentPageNo);
    }
}

auto XournalView::getTextEditor() const -> TextEditor* {
    for (auto&& page: viewPages) {
        if (page->getTextEditor()) {
            return page->getTextEditor();
        }
    }

    return nullptr;
}

auto XournalView::getCache() const -> PdfCache* { return this->cache.get(); }

void XournalView::pageInserted(size_t page) {
    Document* doc = control->getDocument();
    doc->lock_shared();
    auto pageView = std::make_unique<XojPageView>(this, doc->getPage(page));
    doc->unlock_shared();

    viewPages.insert(begin(viewPages) + as_signed(page), std::move(pageView));

    layoutPages();
    // check which pages are visible and select the most visible page
    Layout* layout = this->getLayout();
    layout->updateVisibility();
}

auto XournalView::getZoom() const -> double { return control->getZoomControl()->getZoom(); }

auto XournalView::getDpiScaleFactor() const -> int { return gtk_widget_get_scale_factor(widget); }

void XournalView::clearSelection() {
    EditSelection* sel = GTK_XOURNAL(widget)->selection;
    GTK_XOURNAL(widget)->selection = nullptr;
    delete sel;

    control->setClipboardHandlerSelection(getSelection());

    getCursor()->setMouseSelectionType(CURSOR_SELECTION_NONE);
    control->getToolHandler()->setSelectionEditTools(false, false, false, false);
}

void XournalView::deleteSelection(EditSelection* sel) {
    if (sel == nullptr) {
        sel = getSelection();
    }

    if (sel) {
        auto undo = std::make_unique<DeleteUndoAction>(sel->getSourcePage(), false);
        sel->fillUndoItem(undo.get());
        control->getUndoRedoHandler()->addUndoAction(std::move(undo));

        clearSelection();

        repaintSelection(true);
    }
}

void XournalView::setSelection(EditSelection* selection) {
    clearSelection();
    GTK_XOURNAL(this->widget)->selection = selection;

    control->setClipboardHandlerSelection(getSelection());

    bool canChangeSize = false;
    bool canChangeColor = false;
    bool canChangeFill = false;
    bool canChangeLineStyle = false;
    ToolType drawnWith = TOOL_NONE;

    for (const Element* e: selection->getElementsView()) {
        switch (e->getType()) {
            case ELEMENT_TEXT:
                canChangeColor = true;
                continue;
            case ELEMENT_STROKE: {
                canChangeSize = true;

                const auto* s = dynamic_cast<const Stroke*>(e);
                const ToolType tool = s->getToolType() == StrokeTool::HIGHLIGHTER ? TOOL_HIGHLIGHTER :
                                      s->getToolType() == StrokeTool::ERASER      ? TOOL_ERASER :
                                                                                    TOOL_PEN;
                drawnWith = drawnWith == TOOL_NONE || drawnWith == tool ? tool : TOOL_PEN;
                if (s->getToolType() == StrokeTool::PEN) {
                    // can change everything, leave loop with break
                    canChangeColor = true;
                    canChangeFill = true;
                    canChangeLineStyle = true;
                    break;
                }
                if (s->getToolType() == StrokeTool::HIGHLIGHTER) {
                    canChangeColor = true;
                    canChangeFill = true;
                }
                continue;
            }
            default:
                continue;
        }

        // leave loop
        break;
    }

    control->getToolHandler()->setSelectionEditTools(canChangeColor, canChangeSize, canChangeFill, canChangeLineStyle,
                                                     drawnWith == TOOL_NONE ? TOOL_PEN : drawnWith);

    repaintSelection();
}

void XournalView::repaintSelection(bool evenWithoutSelection) {
    if (evenWithoutSelection) {
        gtk_widget_queue_draw(this->widget);
        return;
    }

    EditSelection* selection = getSelection();
    if (selection == nullptr) {
        return;
    }

    // repaint always the whole widget
    gtk_widget_queue_draw(this->widget);
}

void XournalView::layoutPages() {
    Layout* layout = this->getLayout();
    layout->recalculate();

    // Todo (fabian): the following lines are conceptually wrong, the Layout::layoutPages function is meant to be
    // called by an expose event, but removing it, will break "add page".
    auto rectangle = layout->getVisibleRect();
    layout->layoutPages(std::max<int>(layout->getMinimalWidth(), round_cast<int>(rectangle.width)),
                        std::max<int>(layout->getMinimalHeight(), round_cast<int>(rectangle.height)));
}

auto XournalView::getDisplayHeight() const -> int {
    GtkAllocation allocation = {0};
    gtk_widget_get_allocation(this->widget, &allocation);
    return allocation.height;
}

auto XournalView::getDisplayWidth() const -> int {
    GtkAllocation allocation = {0};
    gtk_widget_get_allocation(this->widget, &allocation);
    return allocation.width;
}

auto XournalView::isPageVisible(size_t page, int* visibleHeight) const -> bool {
    Rectangle<double>* rect = getVisibleRect(page);
    if (rect) {
        if (visibleHeight) {
            *visibleHeight = round_cast<int>(rect->height);
        }

        delete rect;
        return true;
    }
    if (visibleHeight) {
        *visibleHeight = 0;
    }

    return false;
}

void XournalView::documentChanged(DocumentChangeType type) {
    if (type != DOCUMENT_CHANGE_CLEARED && type != DOCUMENT_CHANGE_COMPLETE) {
        return;
    }

    XournalScheduler* scheduler = this->control->getScheduler();

    if (type == DOCUMENT_CHANGE_CLEARED) {
        // Always followed by DOCUMENT_CHANGE_COMPLETE. The document still has its old pages: no need to render them again.
        scheduler->removeAllJobs();
        clearSelection();
        holdFrame();
        return;
    }

    scheduler->lock();
    scheduler->removeAllJobs();

    clearSelection();

    recreatePdfCache();

    Document* doc = control->getDocument();
    doc->lock_shared();

    viewPages.clear();
    size_t pagecount = doc->getPageCount();
    viewPages.reserve(pagecount);
    for (size_t i = 0; i < pagecount; i++) {
        viewPages.emplace_back(std::make_unique<XojPageView>(this, doc->getPage(i)));
    }

    doc->unlock_shared();

    // The caller is going to restore zoom and scroll position, so it is too early to render anything
    scheduler->blockRerenderZoom();
    this->isNewDocument = true;

    layoutPages();
    scrollTo(0);

    scheduler->unlock();

    gtk_widget_queue_draw(this->widget);
}

auto XournalView::getPagesOnScreen() const -> std::vector<XojPageView*> {
    std::vector<XojPageView*> pages;
    const auto area = getLayout()->getVisibleRect();
    for (const auto& p: this->viewPages) {
        if (area.intersects(p->getRect())) {
            pages.push_back(p.get());
        }
    }
    return pages;
}

void XournalView::renderNewDocument() {
    if (!std::exchange(this->isNewDocument, false)) {
        return;
    }
    XournalScheduler* scheduler = this->control->getScheduler();
    scheduler->removeRenderJobs();
    for (auto* p: getPagesOnScreen()) {
        p->rerenderPage();
    }
    preloadPages();
    scheduler->unblockRerenderZoom();
}

void XournalView::holdFrame() {
    // Only for a page that takes unusually long. A busy computer can need more than half a second for an ordinary one
    constexpr guint MAX_HOLD_MS = 2000;

    if (!this->heldFrame) {
        if (!gtk_widget_get_mapped(this->widget)) {
            return;
        }
        const auto pages = getPagesOnScreen();
        if (pages.empty() || !std::all_of(pages.begin(), pages.end(), [](auto* p) { return p->isRendered(); })) {
            return;
        }
        const auto area = getLayout()->getVisibleRect();
        this->heldFrame.reset(gdk_window_create_similar_surface(gtk_widget_get_window(this->widget),
                                                                CAIRO_CONTENT_COLOR, ceil_cast<int>(area.width),
                                                                ceil_cast<int>(area.height)),
                              xoj::util::adopt);
        xoj::util::CairoSPtr cr(cairo_create(this->heldFrame.get()), xoj::util::adopt);
        cairo_translate(cr.get(), -area.x, -area.y);
        gtk_xournal_paint_pages(this->widget, cr.get());
    }

    if (this->heldFrameTimeout) {
        g_source_remove(this->heldFrameTimeout);
    }
    this->heldFrameTimeout = g_timeout_add(MAX_HOLD_MS, xoj::util::wrap_for_once_v<+[](XournalView* self) {
                                               self->heldFrameTimeout = 0;
                                               self->releaseFrame();
                                           }>,
                                           this);
}

void XournalView::traceFirstPictures() {
    if (this->tracedPictures == 0) {
        zournal::startup::mark("first picture");
        this->tracedPictures = 1;
    }
    if (this->tracedPictures == 1) {
        const auto pages = getPagesOnScreen();
        if (!pages.empty() && std::all_of(pages.begin(), pages.end(), [](auto* p) { return p->isRendered(); })) {
            zournal::startup::mark("document visible");
            this->tracedPictures = 2;
        }
    }
}

auto XournalView::paintHeldFrame(cairo_t* cr) -> bool {
    if (!this->heldFrame) {
        return false;
    }
    const auto area = getLayout()->getVisibleRect();
    Util::cairo_set_source_rgbi(cr, this->control->getSettings()->getBackgroundColor());
    cairo_paint(cr);
    cairo_set_source_surface(cr, this->heldFrame.get(), area.x, area.y);
    cairo_paint(cr);

    // Only a part of the window may be painted this time, so everything changes with the next frame
    releaseFrameIfReady();
    return true;
}

void XournalView::releaseFrame() {
    if (!this->heldFrame) {
        return;
    }
    this->heldFrame.reset();
    if (this->heldFrameTimeout) {
        g_source_remove(this->heldFrameTimeout);
        this->heldFrameTimeout = 0;
    }
    gtk_widget_queue_draw(this->widget);
}

auto XournalView::releaseFrameIfReady() -> bool {
    if (!this->heldFrame || this->isNewDocument) {
        return false;
    }
    bool ready = true;
    for (auto* p: getPagesOnScreen()) {
        if (!p->isRendered()) {
            ready = false;
            // E.g. the zoom level has changed in the meantime
            if (!this->control->getScheduler()->hasRenderJob(p)) {
                p->rerenderPage();
            }
        }
    }
    if (ready) {
        releaseFrame();
    }
    return ready;
}

auto XournalView::cut() -> bool {
    size_t p = getCurrentPage();
    if (p == npos || p >= viewPages.size()) {
        return false;
    }

    auto& page = viewPages[p];
    return page->cut();
}

auto XournalView::copy() -> bool {
    size_t p = getCurrentPage();
    if (p == npos || p >= viewPages.size()) {
        return false;
    }

    auto& page = viewPages[p];
    return page->copy();
}

auto XournalView::paste() -> bool {
    size_t p = getCurrentPage();
    if (p == npos || p >= viewPages.size()) {
        return false;
    }

    auto& page = viewPages[p];
    return page->paste();
}

auto XournalView::actionDelete() -> bool {
    size_t p = getCurrentPage();
    if (p == npos || p >= viewPages.size()) {
        return false;
    }

    auto& page = viewPages[p];
    return page->actionDelete();
}

auto XournalView::getDocument() const -> Document* { return control->getDocument(); }

auto XournalView::getViewPages() const -> std::vector<std::unique_ptr<XojPageView>> const& { return viewPages; }

auto XournalView::getCursor() const -> XournalppCursor* { return control->getCursor(); }

auto XournalView::getSelection() const -> EditSelection* {
    g_return_val_if_fail(this->widget != nullptr, nullptr);
    g_return_val_if_fail(GTK_IS_XOURNAL(this->widget), nullptr);

    return GTK_XOURNAL(this->widget)->selection;
}

auto XournalView::getLayout() const -> Layout* { return gtk_xournal_get_layout(getWidget()); }
