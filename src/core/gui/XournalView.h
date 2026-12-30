/*
 * Xournal++
 *
 * The widget which displays the PDF and the drawings
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>  // for size_t
#include <limits>   // for numeric_limits
#include <memory>   // for unique_ptr
#include <string>   // for string
#include <utility>  // for pair
#include <vector>   // for vector

#include <gdk/gdk.h>  // for GdkEventKey, GdkEventExpose
#include <glib.h>     // for gboolean
#include <gtk/gtk.h>  // for GtkWidget, GtkAllocation

#include "control/ToolEnums.h"             // for ToolType
#include "control/zoom/ZoomListener.h"     // for ZoomListener
#include "gui/inputdevices/InputEvents.h"  // for KeyEvent
#include "model/DocumentChangeType.h"      // for DocumentChangeType
#include "model/DocumentListener.h"        // for DocumentListener
#include "pdf/base/XojPdfPage.h"           // for XojPdfRectangle
#include "util/Util.h"                     // for npos
#include "util/raii/CairoWrappers.h"       // for CairoSurfaceSPtr

class Control;
class XournalppCursor;
class Document;
class EditSelection;
class XojPageView;
class XojPdfRectangle;
class PdfCache;
class RepaintHandler;
class ScrollHandling;
class TextEditor;
class HandRecognition;
class Layout;
namespace xoj::util {
template <class T>
class Rectangle;
}  // namespace xoj::util

class CanvasCursor;
namespace zournal {
class DialControl;
}

class XournalView: public DocumentListener, public ZoomListener {
public:
    XournalView(GtkWidget* parent, Control* control, ScrollHandling* scrollHandling);
    ~XournalView() override;

public:
    // Recalculate the layout width and height amd layout the pages with the updated layout size
    void layoutPages();

    void scrollTo(size_t pageNo, XojPdfRectangle rect = {0, 0, -1, -1});

    /// Shows a place on a page (in page coordinates) a little above the middle of the window
    void scrollToPlace(size_t pageNo, double x, double y);

    // Relative navigation in current layout:
    void pageRelativeXY(int offCol, int offRow);

    size_t getCurrentPage() const;

    void clearSelection();

    void layerChanged(size_t page);

    void requestFocus();

    void forceUpdatePagenumbers();

    XojPageView* getViewFor(size_t pageNr) const;

    bool searchTextOnPage(const std::string& text, size_t pageNumber, size_t index, size_t* occurrences,
                          XojPdfRectangle* matchRect);

    bool cut();
    bool copy();
    bool paste();

    void getPasteTarget(double& x, double& y) const;

    bool actionDelete();

    void endTextAllPages(XojPageView* except = nullptr) const;

    void endSplineAllPages() const;

    int getDisplayWidth() const;
    int getDisplayHeight() const;

    bool isPageVisible(size_t page, int* visibleHeight) const;

    void ensureRectIsVisible(int x, int y, int width, int height);

    void setSelection(EditSelection* selection);
    EditSelection* getSelection() const;
    void deleteSelection(EditSelection* sel = nullptr);
    void repaintSelection(bool evenWithoutSelection = false);

    TextEditor* getTextEditor() const;
    std::vector<std::unique_ptr<XojPageView>> const& getViewPages() const;

    Control* getControl() const;
    double getZoom() const;
    int getDpiScaleFactor() const;
    Document* getDocument() const;
    PdfCache* getCache() const;
    RepaintHandler* getRepaintHandler() const;
    GtkWidget* getWidget() const;
    XournalppCursor* getCursor() const;
    CanvasCursor* getCanvasCursor() const { return canvasCursor.get(); }
    Layout* getLayout() const;

    xoj::util::Rectangle<double>* getVisibleRect(size_t page) const;
    xoj::util::Rectangle<double>* getVisibleRect(const XojPageView* redrawable) const;

    /**
     * Recreate the PDF cache, for example after the underlying PDF file has changed
     */
    void recreatePdfCache();

    /**
     * A pen action was detected now, therefore ignore touch events
     * for a short time
     */
    void penActionDetected();

    /**
     * @return Helper class for Touch specific fixes
     */
    HandRecognition* getHandRecognition() const;

    /**
     * @return Scrollbars
     */
    ScrollHandling* getScrollHandling() const;

    zournal::DialControl* getDialControl() const { return dialControl.get(); }

public:
    // ZoomListener interface
    void zoomChanged() override;

public:
    // DocumentListener interface
    void pageSelected(size_t page) override;
    void pageSizeChanged(size_t page) override;
    void pageChanged(size_t page) override;
    void pageInserted(size_t page) override;
    void pageDeleted(size_t page) override;
    void documentChanged(DocumentChangeType type) override;

public:
    // While the document is replaced, the last picture of the old one stays on screen until the visible pages of the new
    // one are rendered. Otherwise empty pages flash up in between.

    /// Render the visible pages of a new document first. Called when it is about to be painted, i.e. scroll position and
    /// zoom are final.
    void renderNewDocument();

    /// @return false if there is no picture to be shown instead of the pages
    bool paintHeldFrame(cairo_t* cr);

    /// For measuring the program start: notes when the window and the document are painted for the first time
    void traceFirstPictures();

    /// Show the pages from now on
    void releaseFrame();

    /// @return whether a held picture was released
    bool releaseFrameIfReady();

public:
    bool onKeyPressEvent(const KeyEvent& event);
    bool onKeyReleaseEvent(const KeyEvent& event);


    // Zournal++ smooth VSync wheel & keyboard scroll animator
    void smoothScrollBy(double dx, double dy, double tauSec = 0.028);
    /// Also ends the movement of the dial
    void stopSmoothScroll();
    static gboolean onSmoothScrollTick(GtkWidget* widget, GdkFrameClock* clock, gpointer data);

    // Zournal++ Stylus Button 1/2 + Space + Z Eyeglass mode state
    bool isSpaceHeld() const;
    bool isSpaceBtnZoomActive() const;
    bool isEyeglassModeActive() const;
    void setSpaceBtnZoomActive(bool active);
    /// Whether dragging zooms: with the Magnifying Glass itself, or with a button that calls it while the page is panned
    bool isMagnifyingGlassActive() const;
    /// Whether the page can be moved: only then the scrollbars appear below a hovering pen
    bool isNavigating() const;

    /**
     * Stylus Button 1, reported by the pen or as the key E. While the Hand is in use it turns the Hand into the Magnifying
     * Glass for as long as it is held.
     */
    void stylusButton1Down(guint32 rawButton, xoj::util::Point<double> pos, const std::string& device,
                           GdkInputSource source, guint32 time);
    void stylusButton1Up(guint32 time);
    void setEyeglassMode(bool active, bool restorePrev = true);
    void notifySpacePanOrZoomUsed();
    XojPageView* getPageForKeys() const;
    void rememberNonEraserTool(ToolType tool);
    ToolType getLastNonEraserTool() const;
    void rememberNonSelectTool(ToolType tool);
    ToolType getLastNonSelectTool() const;
    void onExternalToolSelected(ToolType tool);
    void resetTransientToolStates();

    void onSettingsChanged();

private:
    void fireZoomChanged();

    std::pair<size_t, size_t> preloadPageBounds(size_t page, size_t maxPage);

    /// Render the current page and those around it that are not rendered yet
    void preloadPages();

    static auto clearMemoryTimer(XournalView* widget) -> gboolean;

    void cleanupBufferCache();

    void holdFrame();
    std::vector<XojPageView*> getPagesOnScreen() const;

private:
    /**
     * Scrollbars
     */
    ScrollHandling* scrollHandling = nullptr;

    GtkWidget* widget = nullptr;
    std::unique_ptr<CanvasCursor> canvasCursor;

    std::vector<std::unique_ptr<XojPageView>> viewPages;

    Control* control = nullptr;

    size_t currentPage = 0;
    size_t lastSelectedPage = npos;

    std::unique_ptr<PdfCache> cache;

    /**
     * Handler for rerendering pages / repainting pages
     */
    std::unique_ptr<RepaintHandler> repaintHandler;

    /// See renderNewDocument()
    xoj::util::CairoSurfaceSPtr heldFrame;
    guint heldFrameTimeout = 0;
    bool isNewDocument = false;
    int tracedPictures = 0;

    /**
     * Memory cleanup timeout
     */
    guint cleanupTimeout = std::numeric_limits<guint>::max();

    // Zournal++ hold-Spacebar temporary Hand (vs. Space tap scroll) + dual E tap/hold + Hold Z eyeglass
    bool spaceTempHandActive = false;
    bool spaceUsedForPanOrZoom = false;
    bool spaceShiftAtDown = false;
    bool spacePrevEyeglass = false;
    gint64 spaceDownTimeUs = 0;
    ToolType spacePrevTool = TOOL_HAND;
    bool eKeyHeld = false;
    bool sKeyHeld = false;
    gint64 button1DownTimeUs = 0;
    bool button1Zoomed = false;
    ToolType lastNonEraserTool = TOOL_PEN;
    ToolType lastNonSelectTool = TOOL_PEN;
    bool spaceBtnZoomActive = false;
    bool zKeyHeld = false;
    bool eyeglassModeActive = false;
    ToolType eyeglassPrevTool = TOOL_HAND;

    // Zournal++ Okular-style smooth scroll animator state
    double smoothRemX = 0.0;
    double smoothRemY = 0.0;
    double smoothTauSec = 0.028;
    guint smoothTickId = 0;
    gint64 smoothLastTickUs = 0;

    std::unique_ptr<zournal::DialControl> dialControl;

    friend class Layout;
};
