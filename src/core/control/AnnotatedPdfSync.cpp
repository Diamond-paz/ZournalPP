#include "AnnotatedPdfSync.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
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

uint64_t fnv1aHashFile(const fs::path& p, uintmax_t& outSize) {
    outSize = 0;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) {
        return 0;
    }
    constexpr uint64_t kFnvOffset = 14695981039346656037ULL;
    constexpr uint64_t kFnvPrime = 1099511628211ULL;
    uint64_t h = kFnvOffset;
    std::array<char, 8192> buf{};
    while (ifs) {
        ifs.read(buf.data(), static_cast<std::streamsize>(buf.size()));
        const auto got = ifs.gcount();
        if (got <= 0) {
            break;
        }
        outSize += static_cast<uintmax_t>(got);
        for (std::streamsize i = 0; i < got; ++i) {
            h ^= static_cast<uint8_t>(buf[static_cast<size_t>(i)]);
            h *= kFnvPrime;
        }
    }
    if (ifs.bad()) {
        outSize = 0;
        return 0;
    }
    return h;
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

std::optional<FileRevision> AnnotatedPdfSync::computeFileRevision(const fs::path& p) {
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
    uintmax_t sz = 0;
    const uint64_t hash = fnv1aHashFile(p, sz);
    if (sz == 0) {
        return std::nullopt;
    }
    FileRevision rev;
    rev.mtime = mt;
    rev.size = sz;
    rev.hash = hash;
    rev.valid = true;
    return rev;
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

            res.canonicalKey = canonicalizePathKey(absPath);
            res.loadPath = absPath;
            res.isPdfBacked = true;
            res.isStandaloneAnnotatedPdf = true;
            res.xoppTarget = dir / fs::path(xoj::util::utf8(stem + ".xopp"));
            res.annotatedPdfTarget = absPath;
            return res;
        }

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

void AnnotatedPdfSync::setExternalConflictCallback(std::function<void(const fs::path&)> cb) {
    std::lock_guard<std::mutex> lock(revMutex_);
    onExternalConflict_ = std::move(cb);
}

void AnnotatedPdfSync::recordRevision(const fs::path& p, const FileRevision& rev) {
    if (p.empty() || !rev.valid) {
        return;
    }
    const std::string key = canonicalizePathKey(p);
    std::lock_guard<std::mutex> lock(revMutex_);
    knownRevisions_[key] = rev;
    selfWrittenTimes_[key] = rev.mtime;
}

std::optional<FileRevision> AnnotatedPdfSync::getKnownRevision(const fs::path& p) const {
    if (p.empty()) {
        return std::nullopt;
    }
    const std::string key = canonicalizePathKey(p);
    std::lock_guard<std::mutex> lock(revMutex_);
    auto it = knownRevisions_.find(key);
    if (it == knownRevisions_.end() || !it->second.valid) {
        return std::nullopt;
    }
    return it->second;
}

void AnnotatedPdfSync::recordBaseline(const fs::path& p, const std::optional<FileRevision>& rev) {
    if (p.empty()) {
        return;
    }
    const std::string key = canonicalizePathKey(p);
    std::lock_guard<std::mutex> lock(revMutex_);
    if (rev) {
        auto& known = knownRevisions_[key];
        known = *rev;
        known.seq = writeSeq_.load(std::memory_order_relaxed);
    } else {
        knownRevisions_.erase(key);
    }
}

void AnnotatedPdfSync::recordBaselineFromDisk(const fs::path& p) { recordBaseline(p, computeFileRevision(p)); }

AnnotatedPdfSync::DiskCheck AnnotatedPdfSync::checkDisk(const fs::path& p) const {
    std::error_code ec;
    const bool exists = fs::exists(p, ec);
    if (ec) {
        return DiskCheck::UNREADABLE;
    }
    if (!exists) {
        return DiskCheck::OK;
    }
    const auto disk = computeFileRevision(p);
    if (!disk) {
        // An empty file has nothing to lose
        return fs::file_size(p, ec) == 0 && !ec ? DiskCheck::OK : DiskCheck::UNREADABLE;
    }
    const auto known = getKnownRevision(p);
    return known && known->size == disk->size && known->hash == disk->hash ? DiskCheck::OK : DiskCheck::CHANGED;
}

void AnnotatedPdfSync::reportConflict(const fs::path& p) {
    g_warning("AnnotatedPdfSync: external edit detected on %s; refusing to overwrite without reload",
              char_cast(p.u8string().c_str()));
    std::function<void(const fs::path&)> cb;
    {
        std::lock_guard<std::mutex> lock(revMutex_);
        cb = onExternalConflict_;
    }
    if (cb) {
        cb(p);
    }
}

bool AnnotatedPdfSync::hasExternalModification(const fs::path& p) const {
    if (p.empty()) {
        return false;
    }
    const std::string key = canonicalizePathKey(p);
    std::optional<FileRevision> known;
    {
        std::lock_guard<std::mutex> lock(revMutex_);
        auto it = knownRevisions_.find(key);
        if (it != knownRevisions_.end() && it->second.valid) {
            known = it->second;
        }
    }
    auto cur = computeFileRevision(p);
    if (!cur) {
        return false;
    }
    if (!known) {
        // File appeared externally on disk where we had no baseline
        return true;
    }
    if (cur->size != known->size || cur->hash != known->hash) {
        return true;
    }
    return false;
}

void AnnotatedPdfSync::beginDirectSave(const fs::path& p) {
    if (p.empty()) {
        return;
    }
    const std::string key = canonicalizePathKey(p);
    std::lock_guard<std::mutex> lock(revMutex_);
    inFlightCounts_[key] += 1;
}

void AnnotatedPdfSync::endDirectSave(const fs::path& p, bool success) {
    if (p.empty()) {
        return;
    }
    const std::string key = canonicalizePathKey(p);
    std::optional<FileRevision> fresh;
    if (success) {
        fresh = computeFileRevision(p);
    }
    std::lock_guard<std::mutex> lock(revMutex_);
    if (fresh && fresh->valid) {
        fresh->seq = writeSeq_.fetch_add(1, std::memory_order_acq_rel) + 1;
        knownRevisions_[key] = *fresh;
        selfWrittenTimes_[key] = fresh->mtime;
    }
    auto it = inFlightCounts_.find(key);
    if (it != inFlightCounts_.end()) {
        if (--it->second <= 0) {
            inFlightCounts_.erase(it);
        }
    }
}

bool AnnotatedPdfSync::isWritePendingOrInFlight(const fs::path& p) const {
    if (p.empty()) {
        return false;
    }
    const std::string key = canonicalizePathKey(p);
    {
        std::lock_guard<std::mutex> lock(revMutex_);
        auto it = inFlightCounts_.find(key);
        if (it != inFlightCounts_.end() && it->second > 0) {
            return true;
        }
    }
    {
        std::lock_guard<std::mutex> lock(const_cast<std::mutex&>(mutex_));
        if (pendingXopp_.has_value() && canonicalizePathKey(pendingXopp_->xoppTarget) == key) {
            return true;
        }
        if (pendingPdf_.has_value() && canonicalizePathKey(pendingPdf_->annotatedPdfTarget) == key) {
            return true;
        }
    }
    return false;
}

bool AnnotatedPdfSync::matchesSelfWrittenRevision(const fs::path& p) const {
    if (p.empty()) {
        return false;
    }
    const std::string key = canonicalizePathKey(p);
    std::optional<FileRevision> known;
    {
        std::lock_guard<std::mutex> lock(revMutex_);
        auto it = knownRevisions_.find(key);
        if (it != knownRevisions_.end() && it->second.valid) {
            known = it->second;
        }
    }
    if (!known) {
        return false;
    }
    auto cur = computeFileRevision(p);
    if (!cur) {
        return false;
    }
    return cur->size == known->size && cur->hash == known->hash;
}

void AnnotatedPdfSync::scheduleSync(const Document* liveDoc, const fs::path& xoppTarget,
                                    const fs::path& annotatedPdfTarget) {
    if (!liveDoc || (xoppTarget.empty() && annotatedPdfTarget.empty())) {
        return;
    }
    if (liveDoc->getPdfPageCount() == 0 || liveDoc->getPdfFilepath().empty()) {
        return;
    }

    const uint64_t seq = writeSeq_.fetch_add(1, std::memory_order_acq_rel) + 1;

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
        SyncRequest req{snapshot, xoppTarget, annotatedPdfTarget, seq};
        if (!xoppTarget.empty()) {
            if (!pendingXopp_.has_value() || seq >= pendingXopp_->seq) {
                pendingXopp_ = req;
            }
        }
        if (!annotatedPdfTarget.empty()) {
            if (!pendingPdf_.has_value() || seq >= pendingPdf_->seq) {
                pendingPdf_ = std::move(req);
            }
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

bool AnnotatedPdfSync::isSelfWrittenTime(const fs::path& p, fs::file_time_type observedTime) const {
    if (p.empty()) {
        return false;
    }
    const std::string key = canonicalizePathKey(p);
    std::optional<FileRevision> known;
    bool hasTime = false;
    fs::file_time_type writtenTime{};
    {
        std::lock_guard<std::mutex> lock(revMutex_);
        auto it = knownRevisions_.find(key);
        if (it != knownRevisions_.end() && it->second.valid) {
            known = it->second;
        }
        auto tit = selfWrittenTimes_.find(key);
        if (tit != selfWrittenTimes_.end()) {
            hasTime = true;
            writtenTime = tit->second;
        }
    }
    // Content hash match suppresses self-save prompts regardless of mtime bucket / async delay
    if (known) {
        auto cur = computeFileRevision(p);
        if (cur && cur->size == known->size && cur->hash == known->hash) {
            return true;
        }
        return false;
    }
    if (!hasTime) {
        return false;
    }
    auto diff = observedTime >= writtenTime ? (observedTime - writtenTime) : (writtenTime - observedTime);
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

    struct InFlightGuard {
        AnnotatedPdfSync* self;
        fs::path path;
        explicit InFlightGuard(AnnotatedPdfSync* s, fs::path p): self(s), path(std::move(p)) {
            self->beginDirectSave(path);
        }
        ~InFlightGuard() { self->endDirectSave(path, false); }
    };
    InFlightGuard guard(this, req.xoppTarget);

    // Conflict guard: if an external writer (e.g. LaTeX Workshop PDF Reader) created or modified .xopp
    // since our last load/write, do NOT silently clobber it — notify UI so user can reload (F5).
    auto mayReplace = [&]() {
        const DiskCheck check = checkDisk(req.xoppTarget);
        if (check == DiskCheck::CHANGED) {
            reportConflict(req.xoppTarget);
        } else if (check == DiskCheck::UNREADABLE) {
            g_warning("AnnotatedPdfSync: cannot read %s; not overwriting it", char_cast(req.xoppTarget.u8string().c_str()));
        }
        return check == DiskCheck::OK;
    };
    if (!mayReplace()) {
        return false;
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
        // Remember what we wrote ourselves. Reading the file again after replacing it could pick up another program's write.
        auto tmpRev = computeFileRevision(tmpXopp);
        if (!tmpRev || !mayReplace()) {
            return false;
        }
        if (atomicReplaceFile(tmpXopp, req.xoppTarget)) {
            saver.moveAttachedImages(tmpXopp, req.xoppTarget);
            tmpRev->seq = req.seq;
            recordRevision(req.xoppTarget, *tmpRev);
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
    struct InFlightGuard {
        AnnotatedPdfSync* self;
        fs::path path;
        explicit InFlightGuard(AnnotatedPdfSync* s, fs::path p): self(s), path(std::move(p)) {
            self->beginDirectSave(path);
        }
        ~InFlightGuard() { self->endDirectSave(path, false); }
    };
    InFlightGuard guard(this, req.annotatedPdfTarget);

    fs::path tmpPdf = req.annotatedPdfTarget;
    tmpPdf += ".zournal.tmp";
    try {
        auto pdfe = XojPdfExportFactory::createExport(req.snapshotDoc.get(), nullptr);
        if (pdfe && pdfe->createPdf(tmpPdf, false)) {
            if (atomicReplaceFile(tmpPdf, req.annotatedPdfTarget)) {
                if (auto finalRev = computeFileRevision(req.annotatedPdfTarget)) {
                    finalRev->seq = req.seq;
                    recordRevision(req.annotatedPdfTarget, *finalRev);
                }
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
