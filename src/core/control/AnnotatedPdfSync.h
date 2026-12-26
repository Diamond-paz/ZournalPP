/*
 * Zournal++ (Xournal++ fork)
 *
 * Conflict-free background PDF annotation sync:
 *  - Blank/new journals: NO .xopp, NO _annotated.pdf, NO auto-save.
 *  - PDF-backed documents: writes <base>.xopp strictly AFTER each stroke/edit is
 *    committed to its page/layer, using a monotonically increasing write sequence +
 *    content hash so fast consecutive writes never collide on filesystem mtime granularity.
 *  - Before replacing <base>.xopp, checks disk against the last known self-written or
 *    loaded revision hash so external edits from LaTeX Workshop PDF Reader are never
 *    silently overwritten.
 *  - Debounces the heavier QPDF <base>_annotated.pdf export (~500 ms idle, flushed
 *    synchronously on tab switch / close / quit).
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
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

struct FileRevision {
    fs::file_time_type mtime{};
    uintmax_t size = 0;
    uint64_t hash = 0;
    uint64_t seq = 0;
    bool valid = false;
};

class AnnotatedPdfSync {
public:
    AnnotatedPdfSync();
    ~AnnotatedPdfSync();

    AnnotatedPdfSync(const AnnotatedPdfSync&) = delete;
    AnnotatedPdfSync& operator=(const AnnotatedPdfSync&) = delete;

    static ResolvedOpenTarget resolveOpenTarget(const fs::path& inputPath);
    static std::string canonicalizePathKey(const fs::path& p);
    static std::optional<FileRevision> computeFileRevision(const fs::path& p);

    /**
     * Register a callback invoked (on worker thread) when an unmerged external edit is
     * detected right before writing <base>.xopp, so the UI warns instead of clobbering.
     */
    void setExternalConflictCallback(std::function<void(const fs::path&)> cb);

    /**
     * Record the revision of a file that was loaded (or nothing if there was no such file) as the known clean baseline.
     * Compute the revision before loading, so that a write by another program during the load is noticed later.
     */
    void recordBaseline(const fs::path& p, const std::optional<FileRevision>& rev);

    /**
     * Record the current disk state of a file as the known clean baseline.
     */
    void recordBaselineFromDisk(const fs::path& p);

    /**
     * Returns true if the file on disk differs (size/hash/mtime) from our last known
     * self-written or baseline revision.
     */
    bool hasExternalModification(const fs::path& p) const;

    /**
     * Per-path in-flight guard for manual direct saves (SaveJob / Ctrl+S).
     */
    void beginDirectSave(const fs::path& p);
    void endDirectSave(const fs::path& p, bool success);

    /**
     * Returns true while any async or direct write targeting p is queued or in-flight.
     */
    bool isWritePendingOrInFlight(const fs::path& p) const;

    /**
     * Returns true when disk content (size, hash) matches our last self-written or baseline
     * revision regardless of mtime bucket or async export delay.
     */
    bool matchesSelfWrittenRevision(const fs::path& p) const;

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

    uint64_t lastWriteSeq() const { return writeSeq_.load(std::memory_order_acquire); }

private:
    struct SyncRequest {
        std::shared_ptr<Document> snapshotDoc;
        fs::path xoppTarget;
        fs::path annotatedPdfTarget;
        uint64_t seq = 0;
    };

    enum class DiskCheck { OK, CHANGED, UNREADABLE };

    void workerLoop();
    /// Check whether p can be replaced without losing content that we have never loaded
    DiskCheck checkDisk(const fs::path& p) const;
    void reportConflict(const fs::path& p);
    bool writeXopp(const SyncRequest& req);
    bool writeAnnotatedPdf(const SyncRequest& req);
    void recordRevision(const fs::path& p, const FileRevision& rev);
    std::optional<FileRevision> getKnownRevision(const fs::path& p) const;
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
    std::atomic<uint64_t> writeSeq_{0};
    std::thread worker_;

    mutable std::mutex revMutex_;
    std::unordered_map<std::string, FileRevision> knownRevisions_;
    std::unordered_map<std::string, fs::file_time_type> selfWrittenTimes_;
    std::unordered_map<std::string, int> inFlightCounts_;
    std::function<void(const fs::path&)> onExternalConflict_;
};

}  // namespace zournal
