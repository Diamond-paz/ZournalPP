/*
 * Zournal++ (Xournal++ fork)
 *
 * Conflict-free background PDF annotation sync (Option B Hybrid):
 *  - Blank/new journals: NO .xopp, NO _annotated.pdf, NO auto-save.
 *  - PDF-backed documents: on 1st stroke and every subsequent stroke, atomically writes
 *    <base>.xopp IMMEDIATELY (< 2 ms) for instant cross-app live vector sync, and debounces
 *    the heavier QPDF <base>_annotated.pdf export (~500 ms idle, flushed synchronously on
 *    tab switch / close / quit) so rapid handwriting never stalls CPU or disk I/O.
 *  - Tracks self-written file timestamps so external file watchers never false-trigger.
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <unordered_map>

#include "filesystem.h"

class Document;

namespace zournal {

struct ResolvedOpenTarget {
    std::string canonicalKey;
    fs::path loadPath;
    bool isPdfBacked = false;
    bool isStandaloneAnnotatedPdf = false;
    fs::path xoppTarget;
    fs::path annotatedPdfTarget;
};

class AnnotatedPdfSync {
public:
    AnnotatedPdfSync();
    ~AnnotatedPdfSync();

    AnnotatedPdfSync(const AnnotatedPdfSync&) = delete;
    AnnotatedPdfSync& operator=(const AnnotatedPdfSync&) = delete;

    static ResolvedOpenTarget resolveOpenTarget(const fs::path& inputPath);
    static std::string canonicalizePathKey(const fs::path& p);

    /**
     * Take a fast (<0.2 ms) immutable snapshot of the live PDF-backed Document (cloning only
     * annotated pages) and enqueue an immediate .xopp write + 500 ms idle-debounced QPDF export.
     */
    void scheduleSync(const Document* liveDoc, const fs::path& xoppTarget, const fs::path& annotatedPdfTarget);

    /**
     * Wait until all queued & debounced sync writes (including _annotated.pdf) have finished.
     */
    void flush();

    /**
     * Returns true if the given path was just written by this AnnotatedPdfSync instance
     * (prevents external-change watchers from re-reloading our own writes).
     */
    bool isSelfWrittenTime(const fs::path& p, fs::file_time_type observedTime) const;

private:
    struct SyncRequest {
        std::shared_ptr<Document> snapshotDoc;
        fs::path xoppTarget;
        fs::path annotatedPdfTarget;
    };

    void workerLoop();
    bool writeXopp(const SyncRequest& req);
    bool writeAnnotatedPdf(const SyncRequest& req);
    void recordSelfWrite(const fs::path& p);
    static bool atomicReplaceFile(const fs::path& tmpFile, const fs::path& dstFile);

    std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable doneCv_;
    std::optional<SyncRequest> pendingXopp_;
    std::optional<SyncRequest> pendingPdf_;
    std::chrono::steady_clock::time_point pdfDueAt_{};
    bool flushRequested_ = false;
    bool inFlight_ = false;
    bool stop_ = false;
    std::thread worker_;

    mutable std::mutex selfWriteMutex_;
    std::unordered_map<std::string, fs::file_time_type> selfWrittenTimes_;
};

}  // namespace zournal
