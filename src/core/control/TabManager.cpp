#include "TabManager.h"

#include <algorithm>
#include <utility>

#include <gtk/gtk.h>

#include "control/Control.h"
#include "control/ScrollHandler.h"
#include "control/SyncTexClient.h"
#include "control/jobs/XournalScheduler.h"
#include "control/settings/PageTemplateSettings.h"
#include "control/settings/Settings.h"
#include "control/zoom/ZoomControl.h"
#include "gui/Layout.h"
#include "gui/MainWindow.h"
#include "gui/PageView.h"
#include "gui/TabBar.h"
#include "gui/Win32DarkTitlebar.h"
#include "gui/XournalView.h"
#include "gui/inputdevices/InputContext.h"
#include "gui/scroll/ScrollHandling.h"
#include "gui/sidebar/Sidebar.h"
#include "gui/widgets/XournalWidget.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/XojPage.h"
#include "pdf/base/XojPdfDocument.h"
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

std::optional<fs::file_time_type> safeLastWriteTime(const fs::path& p) {
    if (p.empty()) {
        return std::nullopt;
    }
    std::error_code ec;
    if (!fs::exists(p, ec) || ec) {
        return std::nullopt;
    }
    auto mt = fs::last_write_time(p, ec);
    if (ec) {
        return std::nullopt;
    }
    return mt;
}

}  // namespace

TabManager::TabManager(Control* control): control_(control) {
    externalWatchSourceId_ = g_timeout_add(300, &TabManager::onExternalWatchTick, this);
    if (auto* sync = control_->getAnnotatedPdfSync()) {
        sync->setEventCallback([this](SyncEvent event, const fs::path& file) {
            Util::execInUiThread([this, event, file]() { onSyncEvent(event, file); });
        });
    }
}

TabManager::~TabManager() {
    if (pendingSyncIdleId_ != 0) {
        g_source_remove(pendingSyncIdleId_);
        pendingSyncIdleId_ = 0;
    }
    if (externalWatchSourceId_ != 0) {
        g_source_remove(externalWatchSourceId_);
        externalWatchSourceId_ = 0;
    }
    if (auto* sync = control_->getAnnotatedPdfSync()) {
        sync->setEventCallback({});
    }
}

void TabManager::onSyncEvent(SyncEvent event, const fs::path& file) {
    const std::string name(char_cast(file.filename().u8string()));
    switch (event) {
        case SyncEvent::CONFLICT:
            if (const auto idx = findTabByXoppTarget(file)) {
                tabs_[*idx]->externalUpdatePending = true;
                if (tabBar_ && *idx == activeIndex_) {
                    tabBar_->setExternalUpdateNotice(
                            true, "Changed on disk by another program, so your latest edits are not saved. Click or press "
                                  "F5 to reload; your version is kept as a copy");
                }
            }
            break;
        case SyncEvent::SAVE_FAILED:
            control_->showTransientStatusMessage(
                    "Could not save " + name + ". Your changes are still open here and Zournal++ keeps trying", 8000);
            break;
        case SyncEvent::SAVE_RECOVERED:
            control_->showTransientStatusMessage("Saved " + name, 2500);
            break;
        case SyncEvent::EXPORT_FAILED:
            control_->showTransientStatusMessage(
                    "Could not update " + name + " (is it open in another program?). The next edit tries again", 8000);
            break;
    }
    refreshTabBar();
    control_->updateWindowTitle();
}

void TabManager::attachTabBar(TabBar* bar) {
    tabBar_ = bar;
    if (tabBar_) {
        tabBar_->setCallbacks(
                [this](size_t idx) { switchToTab(idx); },
                [this](size_t idx) { closeTab(idx); },
                [this]() { newBlankTab(); },
                [this]() { reloadActiveTab(); },
                [this]() { control_->showStylusHotkeysSettings(); });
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

bool TabManager::isThemeChosenSinceOpened(const fs::path& filepath) const {
    const auto idx = findTabByCanonicalKey(AnnotatedPdfSync::resolveOpenTarget(filepath).canonicalKey);
    return idx && tabs_[*idx]->themeChoicesWhenOpened != control_->getThemeChoiceCount();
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

std::optional<size_t> TabManager::findTabByXoppTarget(const fs::path& xopp) const {
    const std::string key = AnnotatedPdfSync::canonicalizePathKey(xopp);
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (!key.empty() && AnnotatedPdfSync::canonicalizePathKey(tabs_[i]->xoppTarget) == key) {
            return i;
        }
    }
    return std::nullopt;
}

void TabManager::stashActiveTab() {
    ensureInitialTab();
    TabSession* tab = tabs_[activeIndex_].get();

    // The latest edits have to be queued for this tab before another document takes its place. They are written in the
    // background: there is nothing to wait for.
    if (pendingSyncIdleId_ != 0) {
        dispatchPendingIdleSyncNow();
    }

    control_->clearSelectionEndText();
    if (auto* win = control_->getWindow(); win && win->getXournal()) {
        win->getXournal()->stopSmoothScroll();  // It must not go on in the other document
    }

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

    if (auto* win = control_->getWindow()) {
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
        // Perform layout + scroll immediately on the same frame to eliminate the 2-frame jump/flash!
        if (auto* xv = win->getXournal()) {
            xv->layoutPages();
            if (tab->scrollX > 0.0 || tab->scrollY > 0.0) {
                xv->getLayout()->scrollAbs(tab->scrollX, tab->scrollY);
            } else if (tab->currentPage < control_->getDocument()->getPageCount()) {
                control_->getScrollHandler()->scrollToPage(tab->currentPage);
            }
            xv->forceUpdatePagenumbers();
        }
        control_->updateWindowTitle();
        control_->updatePageActions();
    }

    control_->undoRedoChanged();
    switching_ = false;  // Only now: showing another tab is not an edit that has to be saved
    if (tabBar_) {
        tabBar_->setExternalUpdateNotice(tab->externalUpdatePending);
    }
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
    checkActiveTabExternalChange();
}

std::vector<TabManager::PdfTab> TabManager::getPdfTabs() const {
    std::vector<PdfTab> result;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        const bool active = i == activeIndex_;
        Document* doc = active ? control_->getDocument() : tabs_[i]->stashedDoc.get();
        if (!doc) {
            continue;
        }
        doc->lock_shared();
        fs::path pdf = doc->getPdfPageCount() > 0 ? doc->getPdfFilepath() : fs::path{};
        doc->unlock_shared();
        if (!pdf.empty()) {
            result.insert(active ? result.begin() : result.end(), {tabs_[i]->id, std::move(pdf)});
        }
    }
    return result;
}

bool TabManager::switchToTabWithId(uint64_t id) {
    const auto it = std::find_if(tabs_.begin(), tabs_.end(), [id](const auto& tab) { return tab->id == id; });
    if (switching_ || it == tabs_.end()) {
        return false;
    }
    switchToTab(static_cast<size_t>(it - tabs_.begin()));
    return true;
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

void TabManager::resetLiveDocumentToBlank() {
    // Build a fresh empty Document so pdfDocument, PdfCache, Sidebar thumbnails, and title all reset cleanly!
    Document blankDoc(&tabStashHandler());
    PageTemplateSettings model = control_->getSettings()->getPageTemplateSettings();
    auto page = std::make_shared<XojPage>(model.getPageWidth(), model.getPageHeight());
    page->setBackgroundColor(model.getBackgroundColor());
    page->setBackgroundType(model.getBackgroundType());
    blankDoc.addPage(page);

    Document* liveDoc = control_->getDocument();
    liveDoc->lock();
    *liveDoc = blankDoc;
    liveDoc->unlock();

    control_->getUndoRedoHandler()->clearContents();
    if (auto* win = control_->getWindow()) {
        if (auto* zc = control_->getZoomControl()) {
            zc->updateZoomFitValue();
            zc->setZoomFitMode(true);
        }
        if (auto* xv = win->getXournal()) {
            xv->layoutPages();
            xv->getLayout()->centerHorizontalOnCurrentPage();
            xv->forceUpdatePagenumbers();
        }
        control_->updateWindowTitle();
        control_->updatePageActions();
    }
}

void TabManager::newBlankTab() {
    ensureInitialTab();
    stashActiveTab();

    auto tab = std::make_unique<TabSession>();
    tab->id = nextTabId_++;
    tab->title = _("Untitled");
    tab->isPdfBacked = false;
    tab->hasEverSyncedPdf = false;
    tab->isBlankPristine = true;
    tabs_.push_back(std::move(tab));
    activeIndex_ = tabs_.size() - 1;

    switching_ = true;
    resetLiveDocumentToBlank();
    switching_ = false;
    control_->undoRedoChanged();
    if (tabBar_) {
        tabBar_->setExternalUpdateNotice(false);
    }
    syncActiveTabMetadata();
    refreshTabBar();
}

void TabManager::openFileInTab(const fs::path& filepath, int scrollToPage, std::function<void(bool)> callback) {
    ensureInitialTab();
    if (filepath.empty()) {
        callback(false);
        return;
    }

    const ResolvedOpenTarget target = AnnotatedPdfSync::resolveOpenTarget(filepath);

    // Duplicate-tab focus rule: if already open in any tab, focus that tab AND bring window to foreground!
    if (auto existingIdx = findTabByCanonicalKey(target.canonicalKey)) {
        switchToTab(*existingIdx);
        // Check if external app (e.g. VS Code / LaTeX Workshop) updated the file before focusing
        if (checkActiveTabExternalChange()) {
            reloadActiveTab();
        }
        if (scrollToPage >= 0 && static_cast<size_t>(scrollToPage) < control_->getDocument()->getPageCount()) {
            control_->getScrollHandler()->scrollToPage(static_cast<size_t>(scrollToPage));
        }
        if (auto* win = control_->getGtkWindow()) {
            zournal::win32::bringWindowToForeground(GTK_WIDGET(win));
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

    const uint64_t previousTabId = cur->id;
    if (!reuseCurrent) {
        stashActiveTab();
        auto tab = std::make_unique<TabSession>();
        tab->id = nextTabId_++;
        tabs_.push_back(std::move(tab));
        activeIndex_ = tabs_.size() - 1;
    }

    TabSession* dst = tabs_[activeIndex_].get();
    dst->canonicalKey = target.canonicalKey;
    dst->themeChoicesWhenOpened = control_->getThemeChoiceCount();
    dst->isPdfBacked = target.isPdfBacked;
    dst->xoppTarget = target.xoppTarget;
    dst->annotatedPdfTarget = target.annotatedPdfTarget;
    dst->hasEverSyncedPdf = false;
    dst->isBlankPristine = false;
    dst->externalUpdatePending = false;

    if (auto* sync = control_->getAnnotatedPdfSync(); sync && target.loadPath != target.xoppTarget) {
        // There is no .xopp file yet. If one appears later, it is not ours.
        sync->recordBaseline(target.xoppTarget, std::nullopt);
    }

    switching_ = true;
    control_->openFileWithoutSavingTheCurrentDocument(
            target.loadPath, false, scrollToPage,
            [this, cb = std::move(callback), target, tabId = dst->id, previousTabId](bool ok) mutable {
                switching_ = false;
                if (!ok) {
                    dropFailedTab(tabId, previousTabId);
                }
                if (ok) {
                    if (TabSession* t = activeTab()) {
                        t->canonicalKey = target.canonicalKey;
                        t->isPdfBacked = target.isPdfBacked;
                        t->xoppTarget = target.xoppTarget;
                        t->annotatedPdfTarget = target.annotatedPdfTarget;
                        t->isBlankPristine = false;
                        t->externalUpdatePending = false;
                        if (t->isPdfBacked && control_->getDocument()->getPdfPageCount() > 0 &&
                            !t->xoppTarget.empty() && fs::exists(t->xoppTarget)) {
                            t->hasEverSyncedPdf = true;
                        }
                    }
                    syncActiveTabMetadata();
                    snapshotActiveTabMtimes();
                    if (tabBar_) {
                        tabBar_->setExternalUpdateNotice(false);
                    }
                    Util::execInUiThread([ctrl = control_]() {
                        if (auto* w = ctrl->getWindow(); w && w->getXournal() && w->getXournal()->getLayout()) {
                            w->getXournal()->getLayout()->centerHorizontalOnCurrentPage();
                        }
                    });
                }
                refreshTabBar();
                if (auto* win = control_->getGtkWindow()) {
                    zournal::win32::bringWindowToForeground(GTK_WIDGET(win));
                }
                cb(ok);
            });
}

void TabManager::dropFailedTab(uint64_t tabId, uint64_t previousTabId) {
    // The live document may still be the one of the previous tab. It must not stay in a tab that saves to the file that
    // could not be opened.
    auto find = [this](uint64_t id) {
        return std::find_if(tabs_.begin(), tabs_.end(), [id](const auto& t) { return t->id == id; });
    };
    auto it = find(tabId);
    if (it == tabs_.end()) {
        return;
    }
    if (tabId == previousTabId) {
        auto blank = std::make_unique<TabSession>();
        blank->id = tabId;
        blank->title = _("Untitled");
        *it = std::move(blank);
        return;
    }
    tabs_.erase(it);
    auto prev = find(previousTabId);
    activeIndex_ = prev == tabs_.end() ? 0 : static_cast<size_t>(prev - tabs_.begin());
    restoreActiveTab();
}

void TabManager::closeTab(size_t index) {
    ensureInitialTab();
    if (index >= tabs_.size()) {
        return;
    }

    if (index != activeIndex_) {
        saveTab(index);
        if (isTabDirty(index)) {
            switchToTab(index);
        } else {
            finalizeCloseTab(index);
            return;
        }
    }

    TabSession* cur = tabs_[activeIndex_].get();
    if (cur->isPdfBacked) {
        settleActivePdfTab(/*allowCancel=*/true, [this, idx = activeIndex_](bool ok) {
            if (ok) {
                finalizeCloseTab(idx);
            }
        });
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

void TabManager::settleActivePdfTab(bool allowCancel, std::function<void(bool)> callback) {
    saveTab(activeIndex_);
    if (!hasUnsavedSync()) {
        callback(true);
        return;
    }
    auto* sync = control_->getAnnotatedPdfSync();
    const fs::path xopp = tabs_[activeIndex_]->xoppTarget;
    auto saveCopy = [this, sync, xopp]() {
        if (!saveActiveTabAsCopy()) {
            return false;
        }
        sync->discardUnsaved(xopp);
        return true;
    };
    if (!allowCancel) {
        callback(saveCopy());
        return;
    }

    const bool conflict = sync->getSaveState(xopp) == SaveState::CONFLICT;
    const std::string name(char_cast(xopp.filename().u8string()));

    enum { RETRY = 1, SAVE_COPY, DISCARD, CANCEL };
    std::vector<XojMsgBox::Button> buttons;
    if (!conflict) {
        buttons.emplace_back("Try Again", RETRY);
    }
    buttons.emplace_back("Save a Copy", SAVE_COPY);
    buttons.emplace_back(_("Discard"), DISCARD);
    buttons.emplace_back(_("Cancel"), CANCEL);
    XojMsgBox::askQuestion(
            control_->getGtkWindow(), "Your latest changes are not saved in " + name,
            conflict ? "The file was changed by another program after Zournal++ loaded it." :
                       "The file cannot be written. It may be open in another program.",
            buttons, [this, xopp, saveCopy, callback = std::move(callback)](int response) mutable {
                if (response == RETRY) {
                    settleActivePdfTab(true, std::move(callback));
                    return;
                }
                if (response == SAVE_COPY) {
                    callback(saveCopy());
                    return;
                }
                if (response == DISCARD) {
                    control_->getAnnotatedPdfSync()->discardUnsaved(xopp);
                }
                callback(response == DISCARD);
            });
}

void TabManager::finalizeCloseTab(size_t index) {
    if (index >= tabs_.size()) {
        return;
    }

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
        saveTab(index);
        tabs_.clear();
        auto tab = std::make_unique<TabSession>();
        tab->id = nextTabId_++;
        tab->title = _("Untitled");
        tab->isPdfBacked = false;
        tab->hasEverSyncedPdf = false;
        tab->isBlankPristine = true;
        tabs_.push_back(std::move(tab));
        activeIndex_ = 0;

        switching_ = true;
        resetLiveDocumentToBlank();
        switching_ = false;
        control_->undoRedoChanged();
        if (tabBar_) {
            tabBar_->setExternalUpdateNotice(false);
        }
        syncActiveTabMetadata();
        refreshTabBar();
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

std::optional<fs::path> TabManager::saveActiveTabAsCopy() {
    auto* sync = control_->getAnnotatedPdfSync();
    Document* doc = control_->getDocument();
    std::string error;
    doc->lock_shared();
    fs::path target = tabs_[activeIndex_]->xoppTarget;
    if (target.empty()) {
        target = !doc->getFilepath().empty() ? doc->getFilepath() : doc->getPdfFilepath();
    }
    auto copy = sync->saveConflictCopy(doc, target, &error);
    doc->unlock_shared();
    if (!copy) {
        XojMsgBox::showErrorToUser(control_->getGtkWindow(),
                                   "Could not save a copy of your changes, so nothing was reloaded or closed.\n" + error);
    }
    return copy;
}

bool TabManager::reloadActiveTab() {
    ensureInitialTab();
    control_->clearSelectionEndText();
    saveTab(activeIndex_);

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
        return false;
    }

    // Changes that are not on disk must survive the reload
    std::string copyName;
    if (isTabDirty(activeIndex_)) {
        const auto copy = saveActiveTabAsCopy();
        if (!copy) {
            return false;
        }
        copyName = char_cast(copy->filename().u8string());
        if (tab->isPdfBacked) {
            control_->getAnnotatedPdfSync()->discardUnsaved(tab->xoppTarget);
        }
    }

    const ViewPosition position = captureViewPosition();

    auto reloaded = std::make_shared<bool>(false);
    switching_ = true;
    control_->openFileWithoutSavingTheCurrentDocument(
            reloadPath, false, static_cast<int>(position.page), [this, position, copyName, reloaded](bool ok) {
                *reloaded = ok;
                switching_ = false;
                if (!copyName.empty()) {
                    control_->showTransientStatusMessage("Your unsaved changes are kept in " + copyName, 10000);
                }
                if (!ok) {
                    refreshTabBar();
                    return;
                }
                tabs_[activeIndex_]->externalUpdatePending = false;
                if (tabBar_) {
                    tabBar_->setExternalUpdateNotice(false);
                }
                syncActiveTabMetadata();
                snapshotActiveTabMtimes();
                refreshTabBar();
                restoreViewPosition(position);
            });
    return *reloaded;
}

TabManager::ViewPosition TabManager::captureViewPosition() const {
    ViewPosition pos;
    pos.page = control_->getCurrentPageNo();
    if (auto* zc = control_->getZoomControl()) {
        pos.zoom = zc->getZoom();
        pos.zoomFit = zc->isZoomFitMode();
    }
    if (auto* win = control_->getWindow(); win && win->getXournal() && win->getXournal()->getScrollHandling()) {
        auto* sh = win->getXournal()->getScrollHandling();
        pos.scrollX = gtk_adjustment_get_value(sh->getHorizontal());
        pos.scrollY = gtk_adjustment_get_value(sh->getVertical());
    }
    return pos;
}

void TabManager::restoreViewPosition(const ViewPosition& pos) {
    control_->cancelRememberedView();
    auto* win = control_->getWindow();
    auto* zc = control_->getZoomControl();
    if (!win || !win->getXournal() || !zc) {
        return;
    }
    XournalView* xv = win->getXournal();
    xv->stopSmoothScroll();
    zc->setZoomFitMode(false);
    zc->setZoom(pos.zoom);
    xv->layoutPages();  // Sizes the scrollable area, so that the position below is not cut off
    if (pos.zoomFit) {
        zc->updateZoomFitValue(pos.page);
        zc->setZoomFitMode(true);
    }
    xv->getLayout()->scrollAbs(pos.scrollX, pos.scrollY);
    xv->forceUpdatePagenumbers();
}

size_t TabManager::countDirtyTabs() const {
    size_t n = 0;
    for (size_t i = 0; i < tabs_.size(); ++i) {
        if (isTabDirty(i)) {
            ++n;
        }
    }
    return n;
}

void TabManager::promptDirtyTabsAndProceed(size_t startIdx, bool allowCancel, std::function<void(bool)> callback) {
    for (size_t i = startIdx; i < tabs_.size(); ++i) {
        if (isTabDirty(i)) {
            if (i != activeIndex_) {
                switchToTab(i);
            }
            auto proceed = [this, next = i + 1, allowCancel, cb = std::move(callback)](bool ok) mutable {
                if (!ok) {
                    cb(false);
                    return;
                }
                promptDirtyTabsAndProceed(next, allowCancel, std::move(cb));
            };
            if (tabs_[i]->isPdfBacked) {
                settleActivePdfTab(allowCancel, std::move(proceed));
            } else {
                control_->close(std::move(proceed), /*allowDestroy=*/false, allowCancel, /*forceClose=*/false);
            }
            return;
        }
    }
    saveAllTabs();
    callback(true);
}

void TabManager::confirmQuitWindow(bool allowCancel, std::function<void(bool)> callback) {
    ensureInitialTab();
    saveAllTabs();

    bool warnMulti = true;
    if (auto* settings = control_->getSettings()) {
        settings->getCustomElement("zournalTabs").getBool("warnOnCloseMultipleTabs", warnMulti);
    }

    if (allowCancel && tabs_.size() > 1 && warnMulti) {
        GtkWindow* parent = control_->getGtkWindow();
        GtkWidget* dialog = gtk_dialog_new_with_buttons(
                "Confirm Close - Zournal++", parent,
                static_cast<GtkDialogFlags>(GTK_DIALOG_MODAL | GTK_DIALOG_DESTROY_WITH_PARENT),
                _("Cancel"), GTK_RESPONSE_CANCEL,
                _("Close Tabs"), GTK_RESPONSE_ACCEPT, nullptr);
        gtk_dialog_set_default_response(GTK_DIALOG(dialog), GTK_RESPONSE_ACCEPT);
        gtk_window_set_resizable(GTK_WINDOW(dialog), FALSE);

        GtkWidget* content = gtk_dialog_get_content_area(GTK_DIALOG(dialog));
        gtk_container_set_border_width(GTK_CONTAINER(content), 14);

        GtkWidget* hbox = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 14);
        GtkWidget* icon = gtk_image_new_from_icon_name("dialog-question", GTK_ICON_SIZE_DIALOG);
        gtk_widget_set_valign(icon, GTK_ALIGN_START);
        gtk_box_append(GTK_BOX(hbox), icon);

        GtkWidget* vbox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 10);
        std::string msg = "You are about to close " + std::to_string(tabs_.size()) +
                          " tabs. Are you sure you want to continue?";
        const size_t dirtyCount = countDirtyTabs();
        if (dirtyCount > 0) {
            msg += "\n(" + std::to_string(dirtyCount) +
                   (dirtyCount == 1 ? " unsaved notebook will prompt to save.)"
                                    : " unsaved notebooks will prompt to save.)");
        }
        GtkWidget* label = gtk_label_new(msg.c_str());
        gtk_widget_set_halign(label, GTK_ALIGN_START);
        gtk_label_set_line_wrap(GTK_LABEL(label), TRUE);
        gtk_box_append(GTK_BOX(vbox), label);

        GtkWidget* check = gtk_check_button_new_with_label("Warn me when I attempt to close multiple tabs");
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(check), TRUE);
        gtk_box_append(GTK_BOX(vbox), check);

        gtk_box_append(GTK_BOX(hbox), vbox);
        gtk_box_append(GTK_BOX(content), hbox);
        gtk_widget_show_all(dialog);
        zournal::win32::applyDarkTitlebar(dialog);

        const gint resp = gtk_dialog_run(GTK_DIALOG(dialog));
        const bool keepWarning = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(check)) != FALSE;
        gtk_widget_destroy(dialog);

        if (resp != GTK_RESPONSE_ACCEPT) {
            callback(false);
            return;
        }
        if (auto* settings = control_->getSettings()) {
            settings->getCustomElement("zournalTabs").setBool("warnOnCloseMultipleTabs", keepWarning);
            settings->customSettingsChanged();
        }
    }

    promptDirtyTabsAndProceed(0, allowCancel, std::move(callback));
}

void TabManager::snapshotActiveTabMtimes() {
    if (tabs_.empty()) {
        return;
    }
    TabSession* tab = tabs_[activeIndex_].get();
    tab->observedXoppMtime.reset();  // The next check compares the file with the loaded revision
    Document* doc = control_->getDocument();
    doc->lock_shared();
    const fs::path pdfFp = doc->getPdfFilepath();
    doc->unlock_shared();
    tab->observedPdfMtime = safeLastWriteTime(pdfFp);
    if (auto* sync = control_->getAnnotatedPdfSync()) {
        if (!pdfFp.empty()) {
            sync->recordBaselineFromDisk(pdfFp);
        }
    }
}

bool TabManager::reloadActiveTabPdfBackgroundOnly(const fs::path& sourcePdf) {
    if (switching_ || tabs_.empty() || sourcePdf.empty()) {
        return false;
    }

    // Probe readability first so half-written LaTeX compile outputs never corrupt the live tab
    XojPdfDocument probe;
    GError* probeErr = nullptr;
    const bool probeOk = probe.load(sourcePdf, "", &probeErr) && probe.getPageCount() > 0;
    if (probeErr) {
        g_error_free(probeErr);
    }
    if (!probeOk) {
        return false;
    }

    MainWindow* win = control_->getWindow();
    const ViewPosition position = captureViewPosition();

    Document* liveDoc = control_->getDocument();
    const bool attachPdf = liveDoc->isAttachPdf();
    if (!liveDoc->readPdf(sourcePdf, /*initPages=*/false, attachPdf)) {
        return false;
    }

    // Keep ALL in-memory .xopp strokes, layers, text, LaTeX images, and inserted non-PDF pages!
    // Update sizes of existing PDF-backed pages and append any newly added trailing PDF pages.
    liveDoc->lock();
    const size_t newPdfCount = liveDoc->getPdfPageCount();
    size_t maxExistingPdfNr = 0;
    bool hasAnyPdfPage = false;
    size_t lostAnnotatedPages = 0;
    for (size_t i = 0; i < liveDoc->getPageCount(); ++i) {
        PageRef p = liveDoc->getPage(i);
        if (p && p->getBackgroundType().isPdfPage()) {
            const size_t pnr = p->getPdfPageNr();
            if (pnr != npos) {
                hasAnyPdfPage = true;
                if (pnr > maxExistingPdfNr) {
                    maxExistingPdfNr = pnr;
                }
                if (pnr < newPdfCount) {
                    if (auto pdfPg = liveDoc->getPdfPage(pnr)) {
                        const double w = pdfPg->getWidth();
                        const double h = pdfPg->getHeight();
                        if (w > 0.0 && h > 0.0 && (p->getWidth() != w || p->getHeight() != h)) {
                            p->setSize(w, h);
                        }
                    }
                } else if (p->isAnnotated()) {
                    ++lostAnnotatedPages;
                }
            }
        }
    }
    if (newPdfCount > 0) {
        const size_t startIdx = hasAnyPdfPage ? (maxExistingPdfNr + 1) : 0;
        for (size_t pnr = startIdx; pnr < newPdfCount; ++pnr) {
            if (auto pdfPg = liveDoc->getPdfPage(pnr)) {
                auto newPage = std::make_shared<XojPage>(pdfPg->getWidth(), pdfPg->getHeight());
                newPage->setBackgroundPdfPageNr(pnr);
                liveDoc->addPage(newPage);
            }
        }
    }
    liveDoc->unlock();

    TabSession* tab = tabs_[activeIndex_].get();
    tab->observedPdfMtime = safeLastWriteTime(sourcePdf);
    tab->pendingPdfMtime.reset();
    tab->pendingPdfSize = 0;
    tab->pdfReloadPending = false;
    if (auto* sync = control_->getAnnotatedPdfSync()) {
        sync->recordBaselineFromDisk(sourcePdf);
    }

    if (win && win->getXournal()) {
        XournalView* xv = win->getXournal();
        xv->recreatePdfCache();
        restoreViewPosition(position);
        for (const auto& pv: xv->getViewPages()) {
            if (pv && pv->isVisible()) {
                pv->rerenderPage(/*sizeChanged=*/true);
            }
        }
        if (auto* sb = control_->getSidebar()) {
            sb->repaintAllPreviews();
        }
    }
    control_->updatePageActions();
    if (lostAnnotatedPages == 0) {
        control_->showTransientStatusMessage("PDF reloaded after LaTeX compile", 2500);
    } else {
        control_->showTransientStatusMessage(
                "PDF reloaded after LaTeX compile. " +
                        (lostAnnotatedPages == 1 ? std::string("1 page with notes is") :
                                                   std::to_string(lostAnnotatedPages) + " pages with notes are") +
                        " no longer in the PDF; the notes are kept",
                8000);
    }
    return true;
}

bool TabManager::checkActiveTabPdfCompileReload() {
    if (switching_ || tabs_.empty()) {
        return false;
    }
    TabSession* tab = tabs_[activeIndex_].get();
    if (!tab->isPdfBacked) {
        return false;
    }

    Document* doc = control_->getDocument();
    doc->lock_shared();
    const fs::path pdfFp = doc->getPdfFilepath();
    doc->unlock_shared();
    if (pdfFp.empty()) {
        return false;
    }

    const fs::path sourcePdf = SyncTexClient::resolveSourcePdfPath(pdfFp);
    std::error_code ec;
    if (!fs::exists(sourcePdf, ec) || ec) {
        return false;
    }
    auto mt = safeLastWriteTime(sourcePdf);
    const uintmax_t sz = fs::file_size(sourcePdf, ec);
    if (!mt || ec || sz == 0) {
        return false;
    }

    auto* sync = control_->getAnnotatedPdfSync();
    if (tab->observedPdfMtime && *mt == *tab->observedPdfMtime && !tab->pdfReloadPending) {
        return false;
    }
    const auto now = std::chrono::steady_clock::now();
    if (!tab->pdfReloadPending || !tab->pendingPdfMtime || *tab->pendingPdfMtime != *mt ||
        tab->pendingPdfSize != sz) {
        // Reads the whole file, so only once for each version of it
        if (sync && sync->matchesSelfWrittenRevision(sourcePdf)) {
            tab->observedPdfMtime = mt;
            tab->pdfReloadPending = false;
            return false;
        }
        tab->pdfReloadPending = true;
        tab->pendingPdfMtime = mt;
        tab->pendingPdfSize = sz;
        tab->pdfSettledSince = now;
        return false;
    }

    // Wait ~500 ms after source PDF mtime+size stabilize before probing & swapping
    if (now - tab->pdfSettledSince < std::chrono::milliseconds(500)) {
        return false;
    }

    // Defer reload until pen-up if a stroke is actively in progress or a button of the pen is held
    if (auto* win = control_->getWindow(); win && win->getXournal()) {
        GtkWidget* xw = win->getXournal()->getWidget();
        if (xw && GTK_IS_XOURNAL(xw) && GTK_XOURNAL(xw)->input &&
            GTK_XOURNAL(xw)->input->isBusy()) {
            return false;
        }
    }

    return reloadActiveTabPdfBackgroundOnly(sourcePdf);
}

bool TabManager::checkActiveTabExternalChange() {
    if (switching_ || tabs_.empty()) {
        return false;
    }
    if (pendingSyncIdleId_ != 0) {
        return false;
    }
    TabSession* tab = tabs_[activeIndex_].get();
    if (!tab->isPdfBacked) {
        return false;
    }

    auto* sync = control_->getAnnotatedPdfSync();
    if (sync && (sync->isWritePendingOrInFlight(tab->xoppTarget) ||
                 sync->isWritePendingOrInFlight(tab->annotatedPdfTarget))) {
        return false;
    }

    // Only check external <doc>.xopp edits here (source <doc>.pdf auto-reloads via checkActiveTabPdfCompileReload)
    bool changed = false;
    if (!tab->xoppTarget.empty()) {
        const auto mt = safeLastWriteTime(tab->xoppTarget);
        // Checking reads the whole file. Once a version is known to be someone else's, that stays true until it is
        // loaded or replaced, which ends externalUpdatePending.
        const bool knownToBeForeign = tab->externalUpdatePending && mt == tab->foreignXoppMtime;
        if (mt && mt != tab->observedXoppMtime && !knownToBeForeign) {
            using DiskCheck = AnnotatedPdfSync::DiskCheck;
            const DiskCheck check = sync ? sync->checkDisk(tab->xoppTarget) : DiskCheck::CHANGED;
            if (check == DiskCheck::OK) {
                // Self-written file: advance baseline silently without prompting
                tab->observedXoppMtime = mt;
            } else if (check == DiskCheck::CHANGED) {
                tab->foreignXoppMtime = mt;
                changed = true;
            }  // Otherwise try again next time
        }
    }

    if (changed && !tab->externalUpdatePending) {
        tab->externalUpdatePending = true;
        if (tabBar_) {
            tabBar_->setExternalUpdateNotice(true, "Updated on disk (PDF Reader) — click or press F5 to reload");
        }
    }
    return tab->externalUpdatePending;
}

void TabManager::onActiveTabSelfSaved(const fs::path& savedPath) {
    if (tabs_.empty() || savedPath.empty()) {
        return;
    }
    TabSession* tab = tabs_[activeIndex_].get();
    const std::string savedKey = AnnotatedPdfSync::canonicalizePathKey(savedPath);
    if (!tab->xoppTarget.empty() && AnnotatedPdfSync::canonicalizePathKey(tab->xoppTarget) == savedKey) {
        tab->observedXoppMtime.reset();
        if (tab->externalUpdatePending) {
            tab->externalUpdatePending = false;
            if (tabBar_) {
                tabBar_->setExternalUpdateNotice(false);
            }
        }
    }
    refreshTabBar();
}

void TabManager::onWindowFocused() {
    if (switching_ || tabs_.empty()) {
        return;
    }
    // Auto-reload ONLY compiled source <doc>.pdf; external <doc>.xopp edits keep manual F5 badge!
    checkActiveTabPdfCompileReload();
    checkActiveTabExternalChange();
}

gboolean TabManager::onExternalWatchTick(gpointer data) {
    auto* self = static_cast<TabManager*>(data);
    if (self) {
        self->checkActiveTabPdfCompileReload();
        if (++self->watchTickCounter_ >= 3) {
            self->watchTickCounter_ = 0;
            self->checkActiveTabExternalChange();
        }
    }
    return G_SOURCE_CONTINUE;
}

void TabManager::dispatchPendingIdleSyncNow() {
    if (pendingSyncIdleId_ != 0) {
        g_source_remove(pendingSyncIdleId_);
        pendingSyncIdleId_ = 0;
    }
    if (switching_ || tabs_.empty()) {
        return;
    }
    TabSession* tab = tabs_[activeIndex_].get();
    if (!tab->isPdfBacked) {
        return;
    }
    Document* doc = control_->getDocument();
    doc->lock_shared();
    const bool hasPdf = doc->getPdfPageCount() > 0 && !doc->getPdfFilepath().empty();
    doc->unlock_shared();
    if (!hasPdf || (tab->xoppTarget.empty() && tab->annotatedPdfTarget.empty())) {
        return;
    }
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
    control_->getUndoRedoHandler()->documentSaved();
    control_->updateWindowTitle();
}

gboolean TabManager::onDeferredSyncIdle(gpointer data) {
    auto* self = static_cast<TabManager*>(data);
    if (self) {
        self->pendingSyncIdleId_ = 0;
        self->dispatchPendingIdleSyncNow();
    }
    return G_SOURCE_REMOVE;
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

    // Defer snapshot until the current UI event unwinds so layer->addElement() has ALWAYS finished
    // (fixes missing final stroke when StrokeHandler calls addUndoAction before addElement!).
    if (tab->isPdfBacked && (hasEdit || tab->hasEverSyncedPdf)) {
        if (pendingSyncIdleId_ == 0) {
            pendingSyncIdleId_ = g_idle_add_full(G_PRIORITY_HIGH_IDLE, &TabManager::onDeferredSyncIdle, this, nullptr);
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

void TabManager::saveAllTabs() {
    if (pendingSyncIdleId_ != 0) {
        dispatchPendingIdleSyncNow();
    }
    if (auto* sync = control_->getAnnotatedPdfSync()) {
        sync->flushAllXopp();
    }
}

void TabManager::saveTab(size_t index) {
    if (index == activeIndex_ && pendingSyncIdleId_ != 0) {
        dispatchPendingIdleSyncNow();
    }
    auto* sync = control_->getAnnotatedPdfSync();
    if (!sync || !tabs_[index]->isPdfBacked) {
        return;
    }
    if (tabs_[index]->xoppTarget.empty()) {
        sync->flush();  // The _annotated.pdf is the only place where these edits are saved
    } else {
        sync->flushXopp(tabs_[index]->xoppTarget);
    }
}

std::string TabManager::computeDisplayTitle(const Document* doc, const TabSession& tab) const {
    if (!tab.annotatedPdfTarget.empty() && tab.isPdfBacked) {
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
        // Saved after every edit, unless that failed
        auto* sync = control_->getAnnotatedPdfSync();
        const SaveState state = sync ? sync->getSaveState(tab->xoppTarget) : SaveState::SAVED;
        return state == SaveState::FAILED || state == SaveState::CONFLICT;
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

bool TabManager::hasUnsavedSync() const {
    return !tabs_.empty() && tabs_[activeIndex_]->isPdfBacked && isTabDirty(activeIndex_);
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
