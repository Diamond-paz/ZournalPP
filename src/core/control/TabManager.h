/*
 * Zournal (Xournal++ fork)
 *
 * Multi-file tab manager with duplicate-tab deduplication and PDF annotation sync wiring.
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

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

    /**
     * Open a file in a tab — or immediately focus the existing tab if the canonical document
     * (doc.pdf / doc.xopp / doc_annotated.pdf) is already open!
     */
    void openFileInTab(const fs::path& filepath, int scrollToPage = -1,
                       std::function<void(bool)> callback = [](bool) {});

    /**
     * Create and activate a fresh blank tab (graph #fee7c4, NO auto-save / NO companion files).
     */
    void newBlankTab();

    void switchToTab(size_t index);
    void nextTab();
    void prevTab();
    void closeTab(size_t index);
    void reopenLastClosedTab();
    void reloadActiveTab();

    /**
     * Called by Control::undoRedoChanged() whenever the active document is edited.
     */
    void onActiveDocumentModified();

    /**
     * Sync active tab's title / canonical key from Control::doc (e.g. after Save As or open).
     */
    void syncActiveTabMetadata();

    /**
     * Flush any background PDF annotation sync jobs before closing or quitting.
     */
    void flushAllSyncs();

    void refreshTabBar();

private:
    void stashActiveTab();
    void restoreActiveTab();
    void finalizeCloseTab(size_t index);
    std::string computeDisplayTitle(const Document* doc, const TabSession& tab) const;
    bool isTabDirty(size_t index) const;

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
};

}  // namespace zournal
