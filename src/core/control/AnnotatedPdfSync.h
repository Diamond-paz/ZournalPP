/*
 * Zournal (Xournal++ fork)
 *
 * Conflict-free background PDF annotation sync:
 *  - Blank/new journals: NO .xopp, NO _annotated.pdf, NO auto-save.
 *  - PDF-backed documents: on 1st stroke and every subsequent stroke, atomically writes BOTH
 *    <base>.xopp (~2 ms) AND <base>_annotated.pdf (QPDF overlay) on a dedicated background
 *    worker thread with latest-wins coalescing so ink input never stalls.
 *  - Provides canonical document identity keys so re-opening doc.pdf, doc.xopp, or
 *    doc_annotated.pdf deduplicates cleanly and focuses the already-open tab.
 */

#pragma once

#include <atomic>
#include <condition_variable>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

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

    /**
     * Resolve opening doc.pdf / doc.xopp / doc_annotated.pdf into conflict-free paths
     * and a canonical deduplication key.
     */
    static ResolvedOpenTarget resolveOpenTarget(const fs::path& inputPath);

    /**
     * Compute a normalized case-insensitive canonical key for a filesystem path.
     */
    static std::string canonicalizePathKey(const fs::path& p);

    /**
     * Take a fast (<0.2 ms) immutable snapshot of the live PDF-backed Document (cloning only
     * annotated pages) and enqueue a coalesced background write of xoppTarget + annotatedPdfTarget.
     */
    void scheduleSync(const Document* liveDoc, const fs::path& xoppTarget, const fs::path& annotatedPdfTarget);

    /**
     * Wait until all queued & in-flight sync writes have finished (called on tab close / app quit).
     */
    void flush();

private:
    struct SyncRequest {
        std::shared_ptr<Document> snapshotDoc;
        fs::path xoppTarget;
        fs::path annotatedPdfTarget;
    };

    void workerLoop();
    static bool executeSync(const SyncRequest& req);
    static bool atomicReplaceFile(const fs::path& tmpFile, const fs::path& dstFile);

    std::mutex mutex_;
    std::condition_variable cv_;
    std::condition_variable doneCv_;
    std::optional<SyncRequest> pending_;
    bool inFlight_ = false;
    bool stop_ = false;
    std::thread worker_;
};

}  // namespace zournal
