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
 *  - Debounces the heavier QPDF <base>_annotated.pdf export (~500 ms idle) and runs it on its own thread,
 *    so that nobody waits for it before quitting.
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <unordered_map>

#include "filesystem.h"

class Document;
class ProgressListener;
class SaveHandler;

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

/// Whether the latest changes of a document are in its .xopp file
enum class SaveState {
    SAVED,
    PENDING,   ///< Queued or being written
    FAILED,    ///< Could not be written so far. AnnotatedPdfSync keeps trying.
    CONFLICT,  ///< Not written, because the file on disk has changes that we have never loaded
};

enum class SyncEvent { CONFLICT, SAVE_FAILED, SAVE_RECOVERED, EXPORT_FAILED };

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
     * Register a callback invoked (on worker thread) with the file concerned, e.g. when an unmerged external edit is
     * detected right before writing <base>.xopp, so the UI warns instead of clobbering.
     */
    void setEventCallback(std::function<void(SyncEvent, const fs::path&)> cb);

    /**
     * Record the revision of a file that was loaded (or nothing if there was no such file) as the known clean baseline.
     * Compute the revision before loading, so that a write by another program during the load is noticed later.
     */
    void recordBaseline(const fs::path& p, const std::optional<FileRevision>& rev);

    /**
     * Record the current disk state of a file as the known clean baseline.
     */
    void recordBaselineFromDisk(const fs::path& p);

    enum class DiskCheck {
        OK,         ///< What we loaded or wrote ourselves, or no file at all
        CHANGED,    ///< Has content that we have never loaded
        UNREADABLE  ///< Perhaps only at the moment
    };

    /**
     * Check whether p can be replaced without losing content that we have never loaded. Reads the whole file.
     */
    DiskCheck checkDisk(const fs::path& p) const;

    SaveState getSaveState(const fs::path& xoppTarget) const;

    /**
     * Forget changes that are not in the .xopp file yet
     */
    void discardUnsaved(const fs::path& xoppTarget);

    /**
     * Write a prepared document through a temporary file, so that `target` is either replaced completely or not touched.
     * Unless `overwrite` is set, a target that has changes we have never loaded is left alone.
     * @return SAVED, FAILED or CONFLICT
     */
    SaveState writePrepared(SaveHandler& saver, const fs::path& target, bool overwrite, std::string* error = nullptr,
                            ProgressListener* listener = nullptr);

    /**
     * The current document was written to its .xopp file with writePrepared(), e.g. by Ctrl+S. Ends a conflict.
     */
    void markSaved(const fs::path& xoppTarget);

    /**
     * Save a document next to `target` as <name>.conflict-<date>-<time>.xopp. The caller holds a lock on a live document.
     * @return the path of the copy, or nothing if it could not be written
     */
    std::optional<fs::path> saveConflictCopy(const Document* doc, const fs::path& target, std::string* error = nullptr);

    /**
     * Returns true while any async or direct write targeting p is queued or in-flight.
     * Writes that failed or are in conflict do not count.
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
     * Wait until all queued & debounced sync writes (including _annotated.pdf) have been tried once more.
     * @return true if all changes are in their .xopp files, see getSaveState() otherwise
     */
    bool flush();

    /**
     * Wait until the queued changes of one .xopp file, or of all of them, have been tried once more. Does not wait for
     * _annotated.pdf exports, which can take seconds.
     */
    void flushXopp(const fs::path& xoppTarget);
    void flushAllXopp();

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

    /// The latest unsaved state of a .xopp file. Stays queued until it is written or discarded.
    struct PendingXopp {
        SyncRequest req;
        std::chrono::steady_clock::time_point retryAt{};
        int failures = 0;
        uint64_t triedInFlush = 0;
        uint64_t wantedByFlush = 0;  ///< To be tried at once if larger than triedInFlush
        bool conflict = false;
        bool exportWhenSaved = false;
    };

    struct PendingPdf {
        SyncRequest req;
        std::chrono::steady_clock::time_point dueAt{};
    };

    void xoppLoop();
    void pdfLoop();
    /// Ask for one more try of the entries concerned (all if the key is empty) and wait for it
    void waitForXopp(std::unique_lock<std::mutex>& lock, const std::string& key);
    void beginWrite(const fs::path& p);
    void endWrite(const fs::path& p);
    void emitEvent(SyncEvent event, const fs::path& p) const;
    void finishXopp(const std::string& key, const SyncRequest& req, SaveState result);
    SaveState writeXopp(const SyncRequest& req);
    bool writeAnnotatedPdf(const SyncRequest& req);
    void recordRevision(const fs::path& p, const FileRevision& rev);
    std::optional<FileRevision> getKnownRevision(const fs::path& p) const;
    static bool atomicReplaceFile(const fs::path& tmpFile, const fs::path& dstFile);

    mutable std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable doneCv_;
    std::map<std::string, PendingXopp> pendingXopp_;  ///< by canonical path
    std::map<std::string, PendingPdf> pendingPdf_;    ///< by canonical path of the _annotated.pdf
    uint64_t flushCount_ = 0;
    std::string xoppInFlight_;    ///< Canonical path of the .xopp file being written, if any
    std::string exportInFlight_;  ///< Canonical path of the .xopp file whose _annotated.pdf is being written, if any
    bool exporting_ = false;
    bool stop_ = false;
    std::atomic<uint64_t> writeSeq_{0};
    std::thread xoppThread_;
    std::thread pdfThread_;
    std::mutex writeMutex_;                ///< Held while writing a .xopp file
    std::set<std::string> failedExports_;  ///< Only used by pdfThread_

    mutable std::mutex revMutex_;
    std::unordered_map<std::string, FileRevision> knownRevisions_;
    std::unordered_map<std::string, fs::file_time_type> selfWrittenTimes_;
    std::unordered_map<std::string, int> inFlightCounts_;
    std::function<void(SyncEvent, const fs::path&)> onEvent_;
};

}  // namespace zournal
