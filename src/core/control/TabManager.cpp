#include "TabManager.h"

#include <algorithm>
#include <utility>

#include <gtk/gtk.h>

#include "control/Control.h"
#include "control/ScrollHandler.h"
#include "control/jobs/XournalScheduler.h"
#include "control/zoom/ZoomControl.h"
#include "gui/Layout.h"
#include "gui/MainWindow.h"
#include "gui/TabBar.h"
#include "gui/XournalView.h"
#include "gui/scroll/ScrollHandling.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/XojPage.h"
#include "util/StringUtils.h"
#include "util/Util.h"
#include "util/XojMsgBox.h"
#include "util/i18n.h"

namespace zournal {

namespace {

DocumentHandler& tabStashHandler() {
    static DocumentHandler handler;
    return handler;
}

bool docHasAnyAnnotations(const Document* doc) {
    if (!doc) {
        return false;
    }
    const size_t n = doc->getPageCount();
    for (size_t i = 0; i < n; ++i) {
        if (auto p = doc->getPage(i); p && p->isAnnotated()) {
            return true;
        }
    }
    return false;
}

}  // namespace

TabManager::TabManager(Control* control): control_(control) {}

TabManager::~TabManager() = default;

void TabManager::attachTabBar(TabBar* bar) {
    tabBar_ = bar;
    if (tabBar_) {
        tabBar_->setCallbacks(
                [this](size_t idx) { switchToTab(idx); },
                [this](size_t idx) { closeTab(idx); },
                [this]() { newBlankTab(); });
    }
    refreshTabBar();
}

void TabManager::ensureInitialTab() {
    if (tabs_.empty()) {
        auto tab = std::make_unique<TabSession>();
        tab->id = nextTabId_++;
        tab->title = _("Untitled");
        tab->isBlankPristine = true;
        tabs_.push_back(std::move(tab));
        activeIndex_ = 0;
        refreshTabBar();
    }
}

size_t TabManager::tabCount() const { return tabs_.size(); }

size_t TabManager::activeIndex() const { return activeIndex_; }

TabSession* TabManager::activeTab() {
    ensureInitialTab();
    return tabs_[activeIndex_].get();
}

std::optional<size_t> TabManager::findTabByCanonicalKey(const std::string& canonicalKey) const {
    if (canonicalKey.empty()) {
        return std::nullopt;
    }
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (tabs_[i]->canonicalKey == canonicalKey) {
            return i;
        }
    }
    return std::nullopt;
}

void TabManager::stashActiveTab() {
    ensureInitialTab();
    TabSession* tab = tabs_[activeIndex_].get();

    control_->clearSelectionEndText();

    if (!tab->stashedDoc) {
        tab->stashedDoc = std::make_unique<Document>(&tabStashHandler());
    }

    Document* liveDoc = control_->getDocument();
    liveDoc->lock_shared();
    tab->stashedDoc->lock();
    *tab->stashedDoc = *liveDoc;
    tab->stashedDoc->unlock();
    liveDoc->unlock_shared();

    tab->undoSnapshot = control_->getUndoRedoHandler()->takeSnapshot();
    tab->currentPage = control_->getCurrentPageNo();

    if (auto* zc = control_->getZoomControl()) {
        tab->zoom = zc->getZoom();
        tab->zoomFit = zc->isZoomFitMode();
    }
    if (auto* win = control_->getWindow(); win && win->getXournal() && win->getXournal()->getScrollHandling()) {
        auto* sh = win->getXournal()->getScrollHandling();
        tab->scrollX = gtk_adjustment_get_value(sh->getHorizontal());
        tab->scrollY = gtk_adjustment_get_value(sh->getVertical());
    }
    tab->title = computeDisplayTitle(tab->stashedDoc.get(), *tab);
}

void TabManager::restoreActiveTab() {
    TabSession* tab = tabs_[activeIndex_].get();
    switching_ = true;

    Document* liveDoc = control_->getDocument();
    if (tab->stashedDoc) {
        liveDoc->lock();
        *liveDoc = *tab->stashedDoc;
        liveDoc->unlock();
    }

    control_->getUndoRedoHandler()->restoreSnapshot(std::move(tab->undoSnapshot));

    if (control_->getWindow()) {
        auto* zc = control_->getZoomControl();
        if (zc) {
            if (tab->zoomFit) {
                zc->updateZoomFitValue();
                zc->setZoomFitMode(true);
            } else {
                zc->setZoomFitMode(false);
                zc->setZoom(tab->zoom);
            }
        }
        const double sx = tab->scrollX;
        const double sy = tab->scrollY;
        const size_t page = tab->currentPage;
        Util::execInUiThread([ctrl = control_, sx, sy, page]() {
            if (auto* w = ctrl->getWindow(); w && w->getXournal()) {
                w->getXournal()->layoutPages();
                if (sx > 0.0 || sy > 0.0) {
                    w->getXournal()->getLayout()->scrollAbs(sx, sy);
                } else if (page < ctrl->getDocument()->getPageCount()) {
                    ctrl->getScrollHandler()->scrollToPage(page);
                }
                w->getXournal()->forceUpdatePagenumbers();
            }
            ctrl->updateWindowTitle();
            ctrl->updatePageActions();
        });
    }

    switching_ = false;
    control_->undoRedoChanged();
    refreshTabBar();
}

void TabManager::switchToTab(size_t index) {
    ensureInitialTab();
    if (index >= tabs_.size() || index == activeIndex_) {
        return;
    }
    stashActiveTab();
    activeIndex_ = index;
    restoreActiveTab();
}

void TabManager::nextTab() {
    if (tabs_.size() <= 1) {
        return;
    }
    switchToTab((activeIndex_ + 1) % tabs_.size());
}

void TabManager::prevTab() {
    if (tabs_.size() <= 1) {
        return;
    }
    switchToTab((activeIndex_ + tabs_.size() - 1) % tabs_.size());
}

void TabManager::newBlankTab() {
    ensureInitialTab();
    stashActiveTab();

    auto tab = std::make_unique<TabSession>();
    tab->id = nextTabId_++;
    tab->title = _("Untitled");
    tab->isPdfBacked = false;
    tab->isBlankPristine = true;
    tabs_.push_back(std::move(tab));
    activeIndex_ = tabs_.size() - 1;

    switching_ = true;
    control_->openFileWithoutSavingTheCurrentDocument(fs::path{}, false, -1, [this](bool) {
        switching_ = false;
        syncActiveTabMetadata();
        refreshTabBar();
    });
}

void TabManager::openFileInTab(const fs::path& filepath, int scrollToPage, std::function<void(bool)> callback) {
    ensureInitialTab();
    if (filepath.empty()) {
        callback(false);
        return;
    }

    const ResolvedOpenTarget target = AnnotatedPdfSync::resolveOpenTarget(filepath);

    // Duplicate-tab focus rule: if already open in any tab, focus that tab instead of opening a duplicate!
    if (auto existingIdx = findTabByCanonicalKey(target.canonicalKey)) {
        switchToTab(*existingIdx);
        if (scrollToPage >= 0 && static_cast<size_t>(scrollToPage) < control_->getDocument()->getPageCount()) {
            control_->getScrollHandler()->scrollToPage(static_cast<size_t>(scrollToPage));
        }
        if (auto* win = control_->getGtkWindow()) {
            gtk_window_present(win);
        }
        callback(true);
        return;
    }

    // Decide whether to reuse the current pristine blank tab or create a new tab
    TabSession* cur = activeTab();
    Document* liveDoc = control_->getDocument();
    liveDoc->lock_shared();
    const bool liveEmpty =
            liveDoc->getFilepath().empty() && liveDoc->getPdfFilepath().empty() && !docHasAnyAnnotations(liveDoc);
    liveDoc->unlock_shared();
    const bool reuseCurrent =
            cur->isBlankPristine && liveEmpty && !control_->getUndoRedoHandler()->isChanged();

    if (!reuseCurrent) {
        stashActiveTab();
        auto tab = std::make_unique<TabSession>();
        tab->id = nextTabId_++;
        tabs_.push_back(std::move(tab));
        activeIndex_ = tabs_.size() - 1;
    }

    TabSession* dst = tabs_[activeIndex_].get();
    dst->canonicalKey = target.canonicalKey;
    dst->isPdfBacked = target.isPdfBacked;
    dst->xoppTarget = target.xoppTarget;
    dst->annotatedPdfTarget = target.annotatedPdfTarget;
    dst->hasEverSyncedPdf = false;
    dst->isBlankPristine = false;

    switching_ = true;
    control_->openFileWithoutSavingTheCurrentDocument(
            target.loadPath, false, scrollToPage,
            [this, cb = std::move(callback), target](bool ok) mutable {
                switching_ = false;
                if (ok) {
                    if (TabSession* t = activeTab()) {
                        t->canonicalKey = target.canonicalKey;
                        t->isPdfBacked = target.isPdfBacked;
                        t->xoppTarget = target.xoppTarget;
                        t->annotatedPdfTarget = target.annotatedPdfTarget;
                        t->isBlankPristine = false;
                        // If loaded an existing .xopp with PDF background, preserve its xopp filepath
                        if (t->isPdfBacked && control_->getDocument()->getPdfPageCount() > 0 &&
                            !t->xoppTarget.empty() && fs::exists(t->xoppTarget)) {
                            t->hasEverSyncedPdf = true;
                        }
                    }
                    syncActiveTabMetadata();
                }
                refreshTabBar();
                if (auto* win = control_->getGtkWindow()) {
                    gtk_window_present(win);
                }
                cb(ok);
            });
}

void TabManager::closeTab(size_t index) {
    ensureInitialTab();
    if (index >= tabs_.size()) {
        return;
    }

    // If closing an inactive tab, switch to it first only if it has unsaved changes; otherwise close cleanly
    if (index != activeIndex_) {
        if (isTabDirty(index)) {
            switchToTab(index);
            // fall through to prompt below for now-active tab
        } else {
            finalizeCloseTab(index);
            return;
        }
    }

    TabSession* cur = tabs_[activeIndex_].get();
    if (cur->isPdfBacked) {
        // PDF-backed tabs auto-save on every stroke: flush worker and close immediately with no prompt!
        flushAllSyncs();
        finalizeCloseTab(activeIndex_);
        return;
    }

    if (control_->getUndoRedoHandler()->isChanged()) {
        control_->close(
                [this, idx = activeIndex_](bool ok) {
                    if (ok) {
                        finalizeCloseTab(idx);
                    }
                },
                /*allowDestroy=*/false, /*allowCancel=*/true, /*forceClose=*/false);
        return;
    }

    finalizeCloseTab(activeIndex_);
}

void TabManager::finalizeCloseTab(size_t index) {
    if (index >= tabs_.size()) {
        return;
    }

    // Record closed non-blank tabs so Ctrl+Shift+T can reopen them
    {
        TabSession* closing = tabs_[index].get();
        fs::path reopenPath;
        if (!closing->xoppTarget.empty() && fs::exists(closing->xoppTarget)) {
            reopenPath = closing->xoppTarget;
        } else {
            Document* srcDoc = (index == activeIndex_) ? control_->getDocument() : closing->stashedDoc.get();
            if (srcDoc) {
                srcDoc->lock_shared();
                if (!srcDoc->getPdfFilepath().empty()) {
                    reopenPath = srcDoc->getPdfFilepath();
                } else if (!srcDoc->getFilepath().empty()) {
                    reopenPath = srcDoc->getFilepath();
                }
                srcDoc->unlock_shared();
            }
        }
        if (!closing->isBlankPristine && !reopenPath.empty()) {
            ClosedTabEntry entry;
            entry.filepath = reopenPath;
            if (index == activeIndex_) {
                entry.currentPage = control_->getCurrentPageNo();
                if (auto* zc = control_->getZoomControl()) {
                    entry.zoom = zc->getZoom();
                    entry.zoomFit = zc->isZoomFitMode();
                }
                if (auto* win = control_->getWindow();
                    win && win->getXournal() && win->getXournal()->getScrollHandling()) {
                    auto* sh = win->getXournal()->getScrollHandling();
                    entry.scrollX = gtk_adjustment_get_value(sh->getHorizontal());
                    entry.scrollY = gtk_adjustment_get_value(sh->getVertical());
                }
            } else {
                entry.currentPage = closing->currentPage;
                entry.zoom = closing->zoom;
                entry.zoomFit = closing->zoomFit;
                entry.scrollX = closing->scrollX;
                entry.scrollY = closing->scrollY;
            }
            closedTabs_.push_back(std::move(entry));
            if (closedTabs_.size() > 20) {
                closedTabs_.erase(closedTabs_.begin());
            }
        }
    }

    if (tabs_.size() == 1) {
        // Keep window open with a fresh blank tab
        tabs_.clear();
        auto tab = std::make_unique<TabSession>();
        tab->id = nextTabId_++;
        tab->title = _("Untitled");
        tab->isBlankPristine = true;
        tabs_.push_back(std::move(tab));
        activeIndex_ = 0;

        switching_ = true;
        control_->openFileWithoutSavingTheCurrentDocument(fs::path{}, false, -1, [this](bool) {
            switching_ = false;
            syncActiveTabMetadata();
            refreshTabBar();
        });
        return;
    }

    const bool closingActive = (index == activeIndex_);
    tabs_.erase(tabs_.begin() + static_cast<ptrdiff_t>(index));
    if (closingActive) {
        activeIndex_ = std::min(index, tabs_.size() - 1);
        restoreActiveTab();
    } else {
        if (index < activeIndex_) {
            --activeIndex_;
        }
        refreshTabBar();
    }
}

void TabManager::reopenLastClosedTab() {
    while (!closedTabs_.empty()) {
        ClosedTabEntry entry = std::move(closedTabs_.back());
        closedTabs_.pop_back();
        std::error_code ec;
        if (entry.filepath.empty() || !fs::exists(entry.filepath, ec)) {
            continue;
        }
        openFileInTab(entry.filepath, static_cast<int>(entry.currentPage), [ctrl = control_, entry](bool ok) {
            if (!ok || !ctrl->getWindow()) {
                return;
            }
            Util::execInUiThread([ctrl, entry]() {
                if (auto* zc = ctrl->getZoomControl()) {
                    if (entry.zoomFit) {
                        zc->updateZoomFitValue();
                        zc->setZoomFitMode(true);
                    } else {
                        zc->setZoomFitMode(false);
                        zc->setZoom(entry.zoom);
                    }
                }
                if (auto* w = ctrl->getWindow(); w && w->getXournal()) {
                    if (entry.scrollX > 0.0 || entry.scrollY > 0.0) {
                        w->getXournal()->getLayout()->scrollAbs(entry.scrollX, entry.scrollY);
                    }
                }
            });
        });
        return;
    }
}

void TabManager::reloadActiveTab() {
    ensureInitialTab();
    flushAllSyncs();

    TabSession* tab = tabs_[activeIndex_].get();
    fs::path reloadPath;
    if (!tab->xoppTarget.empty() && fs::exists(tab->xoppTarget)) {
        reloadPath = tab->xoppTarget;
    } else {
        Document* doc = control_->getDocument();
        doc->lock_shared();
        if (!doc->getFilepath().empty()) {
            reloadPath = doc->getFilepath();
        } else if (!doc->getPdfFilepath().empty()) {
            reloadPath = doc->getPdfFilepath();
        }
        doc->unlock_shared();
    }

    if (reloadPath.empty() || !fs::exists(reloadPath)) {
        return;
    }

    const size_t savedPage = control_->getCurrentPageNo();
    double savedZoom = 1.0;
    bool savedFit = true;
    double savedX = 0.0;
    double savedY = 0.0;
    if (auto* zc = control_->getZoomControl()) {
        savedZoom = zc->getZoom();
        savedFit = zc->isZoomFitMode();
    }
    if (auto* win = control_->getWindow(); win && win->getXournal() && win->getXournal()->getScrollHandling()) {
        auto* sh = win->getXournal()->getScrollHandling();
        savedX = gtk_adjustment_get_value(sh->getHorizontal());
        savedY = gtk_adjustment_get_value(sh->getVertical());
    }

    switching_ = true;
    control_->openFileWithoutSavingTheCurrentDocument(
            reloadPath, false, static_cast<int>(savedPage),
            [this, savedPage, savedZoom, savedFit, savedX, savedY](bool ok) {
                switching_ = false;
                if (!ok) {
                    return;
                }
                syncActiveTabMetadata();
                refreshTabBar();
                Util::execInUiThread([ctrl = control_, savedPage, savedZoom, savedFit, savedX, savedY]() {
                    if (auto* zc = ctrl->getZoomControl()) {
                        if (savedFit) {
                            zc->updateZoomFitValue();
                            zc->setZoomFitMode(true);
                        } else {
                            zc->setZoomFitMode(false);
                            zc->setZoom(savedZoom);
                        }
                    }
                    if (auto* w = ctrl->getWindow(); w && w->getXournal()) {
                        w->getXournal()->layoutPages();
                        if (savedX > 0.0 || savedY > 0.0) {
                            w->getXournal()->getLayout()->scrollAbs(savedX, savedY);
                        } else if (savedPage < ctrl->getDocument()->getPageCount()) {
                            ctrl->getScrollHandler()->scrollToPage(savedPage);
                        }
                        w->getXournal()->forceUpdatePagenumbers();
                    }
                });
            });
}

void TabManager::onActiveDocumentModified() {
    if (switching_ || tabs_.empty()) {
        return;
    }
    TabSession* tab = tabs_[activeIndex_].get();
    auto* undo = control_->getUndoRedoHandler();
    const bool hasEdit = undo->canUndo() || undo->canRedo();
    if (hasEdit) {
        tab->isBlankPristine = false;
    }

    // Trigger conflict-free auto-save ONLY for PDF-backed tabs once at least one stroke/edit has occurred!
    if (tab->isPdfBacked && (hasEdit || tab->hasEverSyncedPdf)) {
        Document* doc = control_->getDocument();
        doc->lock_shared();
        const bool hasPdf = doc->getPdfPageCount() > 0 && !doc->getPdfFilepath().empty();
        doc->unlock_shared();

        if (hasPdf && (!tab->xoppTarget.empty() || !tab->annotatedPdfTarget.empty())) {
            tab->hasEverSyncedPdf = true;
            if (!tab->xoppTarget.empty()) {
                doc->lock();
                if (doc->getFilepath().empty()) {
                    doc->setFilepath(tab->xoppTarget);
                }
                doc->unlock();
            }
            if (auto* sync = control_->getAnnotatedPdfSync()) {
                sync->scheduleSync(doc, tab->xoppTarget, tab->annotatedPdfTarget);
            }
            // Mark saved so closing an auto-saved PDF tab never nags
            undo->documentSaved();
        }
    }

    syncActiveTabMetadata();
    refreshTabBar();
}

void TabManager::syncActiveTabMetadata() {
    if (tabs_.empty()) {
        return;
    }
    TabSession* tab = tabs_[activeIndex_].get();
    Document* doc = control_->getDocument();
    doc->lock_shared();
    const fs::path fp = doc->getFilepath();
    const fs::path pdfFp = doc->getPdfFilepath();
    tab->title = computeDisplayTitle(doc, *tab);
    const fs::path ref = !pdfFp.empty() ? pdfFp : fp;
    tab->tooltip = ref.empty() ? std::string() : std::string(char_cast(ref.u8string()));
    if (tab->canonicalKey.empty() && !ref.empty()) {
        tab->canonicalKey = AnnotatedPdfSync::resolveOpenTarget(ref).canonicalKey;
    }
    doc->unlock_shared();
}

void TabManager::flushAllSyncs() {
    if (auto* sync = control_->getAnnotatedPdfSync()) {
        sync->flush();
    }
}

std::string TabManager::computeDisplayTitle(const Document* doc, const TabSession& tab) const {
    if (!tab.annotatedPdfTarget.empty() && tab.isPdfBacked) {
        // Show clean original PDF filename in tab strip
        fs::path pdfName = doc ? doc->getPdfFilepath() : fs::path{};
        if (!pdfName.empty()) {
            return std::string(char_cast(pdfName.filename().u8string()));
        }
        return std::string(char_cast(tab.annotatedPdfTarget.filename().u8string()));
    }
    if (doc) {
        const fs::path& ref = !doc->getFilepath().empty() ? doc->getFilepath() : doc->getPdfFilepath();
        if (!ref.empty()) {
            return std::string(char_cast(ref.filename().u8string()));
        }
    }
    return _("Untitled");
}

bool TabManager::isTabDirty(size_t index) const {
    if (index >= tabs_.size()) {
        return false;
    }
    const TabSession* tab = tabs_[index].get();
    if (tab->isPdfBacked) {
        return false;  // Auto-saved on every stroke
    }
    if (index == activeIndex_) {
        return control_->getUndoRedoHandler()->isChanged();
    }
    const auto& snap = tab->undoSnapshot;
    if (snap.undoList.empty()) {
        return snap.savedUndo != nullptr;
    }
    return snap.savedUndo != snap.undoList.back().get();
}

void TabManager::refreshTabBar() {
    if (!tabBar_) {
        return;
    }
    std::vector<TabItemView> items;
    items.reserve(tabs_.size());
    for (size_t i = 0; i < tabs_.size(); ++i) {
        TabItemView v;
        v.title = tabs_[i]->title;
        v.tooltip = tabs_[i]->tooltip;
        v.active = (i == activeIndex_);
        v.dirty = isTabDirty(i);
        items.push_back(std::move(v));
    }
    tabBar_->rebuild(items);
}

}  // namespace zournal
