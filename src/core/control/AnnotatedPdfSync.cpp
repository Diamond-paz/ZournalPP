#include "AnnotatedPdfSync.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstring>
#include <thread>

#include <glib.h>

#include "control/xojfile/SaveHandler.h"
#include "model/Document.h"
#include "model/DocumentHandler.h"
#include "model/XojPage.h"
#include "pdf/base/XojPdfExport.h"
#include "pdf/base/XojPdfExportFactory.h"
#include "util/StringUtils.h"
#include "util/utf8_view.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#endif

namespace zournal {

namespace {

constexpr auto kPdfExportDebounce = std::chrono::milliseconds(500);

std::string toLowerAscii(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

bool endsWithIcase(const std::string& str, const std::string& suffix) {
    if (str.size() < suffix.size()) {
        return false;
    }
    return toLowerAscii(str.substr(str.size() - suffix.size())) == toLowerAscii(suffix);
}

DocumentHandler& snapshotDummyHandler() {
    static DocumentHandler handler;
    return handler;
}

}  // namespace

std::string AnnotatedPdfSync::canonicalizePathKey(const fs::path& p) {
    if (p.empty()) {
        return {};
    }
    std::error_code ec;
    fs::path norm = fs::weakly_canonical(p, ec);
    if (ec) {
        norm = fs::absolute(p, ec);
        if (ec) {
            norm = p;
        }
    }
    std::string utf8(char_cast(norm.lexically_normal().u8string()));
#ifdef _WIN32
    std::replace(utf8.begin(), utf8.end(), '\\', '/');
    return toLowerAscii(utf8);
#else
    return utf8;
#endif
}

ResolvedOpenTarget AnnotatedPdfSync::resolveOpenTarget(const fs::path& inputPath) {
    ResolvedOpenTarget res;
    if (inputPath.empty()) {
        return res;
    }

    std::error_code ec;
    fs::path absPath = fs::absolute(inputPath, ec);
    if (ec) {
        absPath = inputPath;
    }
    res.loadPath = absPath;

    const std::string extLower = toLowerAscii(std::string(char_cast(absPath.extension().u8string())));
    const fs::path dir = absPath.parent_path();
    const std::string stem(char_cast(absPath.stem().u8string()));

    if (extLower == ".pdf") {
        constexpr const char* kSuffix = "_annotated";
        if (endsWithIcase(stem, kSuffix) && stem.size() > std::strlen(kSuffix)) {
            const std::string baseStem = stem.substr(0, stem.size() - std::strlen(kSuffix));
            const fs::path siblingPdf = dir / fs::path(xoj::util::utf8(baseStem + ".pdf"));
            const fs::path siblingXopp = dir / fs::path(xoj::util::utf8(baseStem + ".xopp"));

            if (fs::exists(siblingPdf, ec) && fs::exists(siblingXopp, ec)) {
                auto annTime = fs::last_write_time(absPath, ec);
                std::error_code ec2;
                auto xoppTime = fs::last_write_time(siblingXopp, ec2);
                const bool xoppIsCurrent =
                        (!ec && !ec2) ? (annTime <= xoppTime + std::chrono::seconds(5)) : true;

                res.canonicalKey = canonicalizePathKey(siblingPdf);
                res.isPdfBacked = true;
                res.annotatedPdfTarget = absPath;

                if (xoppIsCurrent) {
                    res.loadPath = siblingXopp;
                    res.xoppTarget = siblingXopp;
                    res.isStandaloneAnnotatedPdf = false;
                } else {
                    res.loadPath = absPath;
                    res.xoppTarget = fs::path{};
                    res.isStandaloneAnnotatedPdf = true;
                }
                return res;
            }

            // Standalone *_annotated.pdf (no sibling base pdf+xopp): update in-place, never double-suffix
            res.canonicalKey = canonicalizePathKey(absPath);
            res.loadPath = absPath;
            res.isPdfBacked = true;
            res.isStandaloneAnnotatedPdf = true;
            res.xoppTarget = dir / fs::path(xoj::util::utf8(stem + ".xopp"));
            res.annotatedPdfTarget = absPath;
            return res;
        }

        // Standard PDF file (doc.pdf)
        const fs::path siblingXopp = dir / fs::path(xoj::util::utf8(stem + ".xopp"));
        const fs::path annotatedPdf = dir / fs::path(xoj::util::utf8(stem + "_annotated.pdf"));

        res.canonicalKey = canonicalizePathKey(absPath);
        res.isPdfBacked = true;
        res.xoppTarget = siblingXopp;
        res.annotatedPdfTarget = annotatedPdf;
        if (fs::exists(siblingXopp, ec)) {
            res.loadPath = siblingXopp;
        } else {
            res.loadPath = absPath;
        }
        return res;
    }

    if (extLower == ".xopp" || extLower == ".xoj") {
        const fs::path siblingPdf = dir / fs::path(xoj::util::utf8(stem + ".pdf"));
        if (fs::exists(siblingPdf, ec)) {
            res.canonicalKey = canonicalizePathKey(siblingPdf);
            res.isPdfBacked = true;
            res.xoppTarget = absPath;
            if (endsWithIcase(stem, "_annotated")) {
                res.annotatedPdfTarget = siblingPdf;
            } else {
                res.annotatedPdfTarget = dir / fs::path(xoj::util::utf8(stem + "_annotated.pdf"));
            }
            return res;
        }
        res.canonicalKey = canonicalizePathKey(absPath);
        res.isPdfBacked = false;
        return res;
    }

    res.canonicalKey = canonicalizePathKey(absPath);
    res.isPdfBacked = false;
    return res;
}

AnnotatedPdfSync::AnnotatedPdfSync() {
    worker_ = std::thread([this]() { workerLoop(); });
}

AnnotatedPdfSync::~AnnotatedPdfSync() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        flushRequested_ = true;
    }
    cv_.notify_all();
    if (worker_.joinable()) {
        worker_.join();
    }
}

void AnnotatedPdfSync::scheduleSync(const Document* liveDoc, const fs::path& xoppTarget,
                                    const fs::path& annotatedPdfTarget) {
    if (!liveDoc || (xoppTarget.empty() && annotatedPdfTarget.empty())) {
        return;
    }
    if (liveDoc->getPdfPageCount() == 0 || liveDoc->getPdfFilepath().empty()) {
        return;
    }

    // Build a fast (<0.2 ms) lock-free immutable snapshot Document on the UI thread.
    // Only pages that contain annotations are cloned; unannotated PDF pages share PageRef safely.
    auto snapshot = std::make_shared<Document>(&snapshotDummyHandler());
    snapshot->lock();
    *snapshot = *liveDoc;
    const size_t nPages = snapshot->getPageCount();
    for (size_t i = 0; i < nPages; ++i) {
        PageRef p = snapshot->getPage(i);
        if (p && p->isAnnotated()) {
            auto copy = std::make_shared<XojPage>(*p);
            snapshot->deletePage(i);
            snapshot->insertPage(copy, i);
        }
    }
    if (!xoppTarget.empty()) {
        snapshot->setFilepath(xoppTarget);
    }
    snapshot->unlock();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        SyncRequest req{snapshot, xoppTarget, annotatedPdfTarget};
        if (!xoppTarget.empty()) {
            pendingXopp_ = req;
        }
        if (!annotatedPdfTarget.empty()) {
            pendingPdf_ = std::move(req);
            pdfDueAt_ = std::chrono::steady_clock::now() + kPdfExportDebounce;
        }
    }
    cv_.notify_one();
}

void AnnotatedPdfSync::flush() {
    std::unique_lock<std::mutex> lock(mutex_);
    if (!pendingXopp_.has_value() && !pendingPdf_.has_value() && !inFlight_) {
        return;
    }
    flushRequested_ = true;
    cv_.notify_all();
    doneCv_.wait(lock, [this]() { return !pendingXopp_.has_value() && !pendingPdf_.has_value() && !inFlight_; });
    flushRequested_ = false;
}

void AnnotatedPdfSync::recordSelfWrite(const fs::path& p) {
    if (p.empty()) {
        return;
    }
    std::error_code ec;
    auto mt = fs::last_write_time(p, ec);
    if (!ec) {
        std::lock_guard<std::mutex> lock(selfWriteMutex_);
        selfWrittenTimes_[canonicalizePathKey(p)] = mt;
    }
}

bool AnnotatedPdfSync::isSelfWrittenTime(const fs::path& p, fs::file_time_type observedTime) const {
    if (p.empty()) {
        return false;
    }
    const std::string key = canonicalizePathKey(p);
    std::lock_guard<std::mutex> lock(selfWriteMutex_);
    auto it = selfWrittenTimes_.find(key);
    if (it == selfWrittenTimes_.end()) {
        return false;
    }
    auto diff = observedTime >= it->second ? (observedTime - it->second) : (it->second - observedTime);
    return diff <= std::chrono::milliseconds(150);
}

void AnnotatedPdfSync::workerLoop() {
    for (;;) {
        std::optional<SyncRequest> xoppJob;
        std::optional<SyncRequest> pdfJob;

        {
            std::unique_lock<std::mutex> lock(mutex_);
            for (;;) {
                const auto now = std::chrono::steady_clock::now();
                const bool pdfReady = pendingPdf_.has_value() && (flushRequested_ || stop_ || now >= pdfDueAt_);
                if (pendingXopp_.has_value() || pdfReady) {
                    if (pendingXopp_.has_value()) {
                        xoppJob = std::move(pendingXopp_);
                        pendingXopp_.reset();
                    }
                    if (pdfReady) {
                        pdfJob = std::move(pendingPdf_);
                        pendingPdf_.reset();
                    }
                    inFlight_ = true;
                    break;
                }
                if (stop_) {
                    return;
                }
                if (pendingPdf_.has_value()) {
                    cv_.wait_until(lock, pdfDueAt_);
                } else {
                    cv_.wait(lock);
                }
            }
        }

        if (xoppJob) {
            writeXopp(*xoppJob);
        }
        if (pdfJob) {
            writeAnnotatedPdf(*pdfJob);
        }

        {
            std::lock_guard<std::mutex> lock(mutex_);
            inFlight_ = false;
        }
        doneCv_.notify_all();
    }
}

bool AnnotatedPdfSync::atomicReplaceFile(const fs::path& tmpFile, const fs::path& dstFile) {
#ifdef _WIN32
    const std::wstring wTmp = tmpFile.wstring();
    const std::wstring wDst = dstFile.wstring();
    for (int attempt = 0; attempt < 6; ++attempt) {
        if (MoveFileExW(wTmp.c_str(), wDst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
            return true;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(30 * (attempt + 1)));
    }
    g_warning("AnnotatedPdfSync: MoveFileExW failed (%lu) replacing %s", static_cast<unsigned long>(GetLastError()),
              char_cast(dstFile.u8string().c_str()));
    return false;
#else
    std::error_code ec;
    fs::rename(tmpFile, dstFile, ec);
    if (ec) {
        g_warning("AnnotatedPdfSync: rename failed (%s) replacing %s", ec.message().c_str(),
                  char_cast(dstFile.u8string().c_str()));
        return false;
    }
    return true;
#endif
}

bool AnnotatedPdfSync::writeXopp(const SyncRequest& req) {
    if (req.xoppTarget.empty()) {
        return true;
    }
    fs::path tmpXopp = req.xoppTarget;
    tmpXopp += ".zournal.tmp";
    try {
        SaveHandler saver;
        saver.prepareSave(req.snapshotDoc.get(), req.xoppTarget);
        saver.saveTo(tmpXopp);
        if (!saver.getErrorMessage().empty()) {
            g_warning("AnnotatedPdfSync: .xopp save error: %s", saver.getErrorMessage().c_str());
            return false;
        }
        if (atomicReplaceFile(tmpXopp, req.xoppTarget)) {
            recordSelfWrite(req.xoppTarget);
            return true;
        }
        return false;
    } catch (const std::exception& e) {
        g_warning("AnnotatedPdfSync: .xopp exception: %s", e.what());
        return false;
    }
}

bool AnnotatedPdfSync::writeAnnotatedPdf(const SyncRequest& req) {
    if (req.annotatedPdfTarget.empty()) {
        return true;
    }
    fs::path tmpPdf = req.annotatedPdfTarget;
    tmpPdf += ".zournal.tmp";
    try {
        auto pdfe = XojPdfExportFactory::createExport(req.snapshotDoc.get(), nullptr);
        if (pdfe && pdfe->createPdf(tmpPdf, false)) {
            if (atomicReplaceFile(tmpPdf, req.annotatedPdfTarget)) {
                recordSelfWrite(req.annotatedPdfTarget);
                return true;
            }
            return false;
        }
        g_warning("AnnotatedPdfSync: PDF export error: %s",
                  pdfe ? pdfe->getLastError().c_str() : "null exporter");
        return false;
    } catch (const std::exception& e) {
        g_warning("AnnotatedPdfSync: PDF export exception: %s", e.what());
        return false;
    }
}

}  // namespace zournal
