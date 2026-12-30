/*
 * Zournal++ (Xournal++ fork)
 *
 * Multi-file tab manager with duplicate-tab deduplication, Okular-style multi-tab close
 * confirmation, external file-change watcher (F5 / idle focus reload), and PDF sync wiring.
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <glib.h>

#include "control/AnnotatedPdfSync.h"
#include "filesystem.h"
#include "undo/UndoRedoHandler.h"

class Control;
class Document;

namespace zournal {

class TabBar;

struct TabSession {
    uint64_t id = 0;
    std::string title = "Untitled";
    std::string tooltip;
    std::string canonicalKey;
    /// Control::getThemeChoiceCount() when the document was opened
    unsigned int themeChoicesWhenOpened = 0;

    std::unique_ptr<Document> stashedDoc;
    UndoRedoHandler::Snapshot undoSnapshot;

    size_t currentPage = 0;
    double zoom = 1.0;
    bool zoomFit = true;
    double scrollX = 0.0;
    double scrollY = 0.0;

    bool isPdfBacked = false;
    bool hasEverSyncedPdf = false;
    bool isBlankPristine = true;
    fs::path xoppTarget;
    fs::path annotatedPdfTarget;

    // External modification tracking (Option B Hybrid sync)
    std::optional<fs::file_time_type> observedXoppMtime;
    std::optional<fs::file_time_type> foreignXoppMtime;  ///< Of the version that is known to be someone else's
    std::optional<fs::file_time_type> observedPdfMtime;
    std::optional<fs::file_time_type> pendingPdfMtime;
    uintmax_t pendingPdfSize = 0;
    std::chrono::steady_clock::time_point pdfSettledSince{};
    bool pdfReloadPending = false;
    bool externalUpdatePending = false;
};

class TabManager {
public:
    explicit TabManager(Control* control);
    ~TabManager();

    void attachTabBar(TabBar* bar);
    void ensureInitialTab();

    size_t tabCount() const;
    size_t activeIndex() const;
    TabSession* activeTab();

    std::optional<size_t> findTabByCanonicalKey(const std::string& canonicalKey) const;

    /// True if the file is open in a tab and the user has chosen a theme since it was opened
    bool isThemeChosenSinceOpened(const fs::path& filepath) const;

    /**
     * Open a file in a tab — or immediately focus the existing tab (and bring window to foreground)
     * if the canonical document (doc.pdf / doc.xopp / doc_annotated.pdf) is already open!
     */
    void openFileInTab(const fs::path& filepath, int scrollToPage = -1,
                       std::function<void(bool)> callback = [](bool) {});

    /**
     * Create and activate a fresh blank tab (white graph paper, NO auto-save / NO companion files).
     */
    void newBlankTab();

    void switchToTab(size_t index);

    struct PdfTab {
        uint64_t id = 0;
        fs::path pdf;
    };
    /// The tabs whose document has a PDF, the active one first
    std::vector<PdfTab> getPdfTabs() const;
    /// Returns false if the tab is gone, or if a document is being opened right now
    bool switchToTabWithId(uint64_t id);

    void nextTab();
    void prevTab();
    void closeTab(size_t index);
    void reopenLastClosedTab();
    /// Unsaved changes are kept as a copy. Returns false if the file could not be reloaded.
    bool reloadActiveTab();

    /**
     * Okular-style multi-tab close confirmation when quitting the window with >1 tabs open,
     * followed by flushing all PDF syncs and verifying any unsaved non-PDF tabs.
     */
    void confirmQuitWindow(bool allowCancel, std::function<void(bool)> callback);

    /**
     * Called when main window gains focus: checks external changes and auto-reloads cleanly if idle.
     */
    void onWindowFocused();

    /**
     * Called by Control::undoRedoChanged() whenever the active document is edited.
     */
    void onActiveDocumentModified();

    /**
     * Sync active tab's title / canonical key from Control::doc (e.g. after Save As or open).
     */
    void syncActiveTabMetadata();

    /**
     * Called by Control::resetSavedStatus() after a manual save (Ctrl+S) completes.
     */
    void onActiveTabSelfSaved(const fs::path& savedPath);

    /**
     * True if the active PDF tab has changes that could not be written to its .xopp file
     */
    bool hasUnsavedSync() const;

    /**
     * Wait until the latest edits of all tabs are in their .xopp files, or could not be written. Exports of
     * _annotated.pdf continue in the background.
     */
    void saveAllTabs();

    void refreshTabBar();

private:
    void stashActiveTab();
    void restoreActiveTab();
    void resetLiveDocumentToBlank();
    void dispatchPendingIdleSyncNow();
    /// Like saveAllTabs(), for one tab
    void saveTab(size_t index);
    void finalizeCloseTab(size_t index);
    void dropFailedTab(uint64_t tabId, uint64_t previousTabId);
    std::optional<size_t> findTabByXoppTarget(const fs::path& xopp) const;
    void snapshotActiveTabMtimes();

    /// Exactly where the user is looking at in the document
    struct ViewPosition {
        size_t page = 0;
        double zoom = 1.0;
        bool zoomFit = true;
        double scrollX = 0.0;
        double scrollY = 0.0;
    };
    ViewPosition captureViewPosition() const;
    /// Call this once the document is loaded. Nothing that is still queued for the document moves the view afterwards.
    void restoreViewPosition(const ViewPosition& pos);
    bool checkActiveTabExternalChange();
    bool checkActiveTabPdfCompileReload();
    bool reloadActiveTabPdfBackgroundOnly(const fs::path& sourcePdf);
    void onSyncEvent(SyncEvent event, const fs::path& file);
    /// Keep the active tab's unsaved changes in a new file next to the original one. Shows an error if this fails.
    std::optional<fs::path> saveActiveTabAsCopy();
    /// Save the active PDF tab. If that is not possible, ask what to do. The callback gets false if the tab must stay.
    void settleActivePdfTab(bool allowCancel, std::function<void(bool)> callback);
    void promptDirtyTabsAndProceed(size_t startIdx, bool allowCancel, std::function<void(bool)> callback);
    std::string computeDisplayTitle(const Document* doc, const TabSession& tab) const;
    bool isTabDirty(size_t index) const;
    size_t countDirtyTabs() const;

    static gboolean onExternalWatchTick(gpointer data);
    static gboolean onDeferredSyncIdle(gpointer data);

    struct ClosedTabEntry {
        fs::path filepath;
        size_t currentPage = 0;
        double zoom = 1.0;
        bool zoomFit = true;
        double scrollX = 0.0;
        double scrollY = 0.0;
    };

    Control* control_ = nullptr;
    TabBar* tabBar_ = nullptr;
    std::vector<std::unique_ptr<TabSession>> tabs_;
    std::vector<ClosedTabEntry> closedTabs_;
    size_t activeIndex_ = 0;
    uint64_t nextTabId_ = 1;
    bool switching_ = false;
    guint externalWatchSourceId_ = 0;
    guint pendingSyncIdleId_ = 0;
    int watchTickCounter_ = 0;
};

}  // namespace zournal
