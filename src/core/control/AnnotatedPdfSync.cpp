#include "AnnotatedPdfSync.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <memory>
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

std::chrono::seconds retryDelay(int failures) {
    constexpr std::array<int, 4> delays = {1, 2, 5, 10};
    return std::chrono::seconds(delays[std::min(static_cast<size_t>(failures), delays.size()) - 1]);
}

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

/// FNV-1a, but with 8 bytes at a time: PDFs can be large, and some are read on the UI thread. The value only tells
/// versions of a file apart while the program runs. It is never stored.
uint64_t hashFile(const fs::path& p, uintmax_t& outSize) {
    outSize = 0;
    std::ifstream ifs(p, std::ios::binary);
    if (!ifs) {
        return 0;
    }
    constexpr uint64_t kFnvOffset = 14695981039346656037ULL;
    constexpr uint64_t kFnvPrime = 1099511628211ULL;
    constexpr size_t kBlockSize = 256 * 1024;  // Only the last block is not a multiple of 8 bytes
    const auto block = std::make_unique_for_overwrite<char[]>(kBlockSize);
    uint64_t h = kFnvOffset;
    while (ifs) {
        ifs.read(block.get(), kBlockSize);
        const auto got = static_cast<size_t>(ifs.gcount());
        outSize += got;
        size_t i = 0;
        for (uint64_t word = 0; i + sizeof(word) <= got; i += sizeof(word)) {
            std::memcpy(&word, block.get() + i, sizeof(word));
            h = (h ^ word) * kFnvPrime;
            h ^= h >> 32;  // A product only carries differences to higher bits
        }
        for (; i < got; ++i) {
            h = (h ^ static_cast<uint8_t>(block[i])) * kFnvPrime;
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
    // Every folder on the way is looked up on the disk, which takes even longer while a file is being saved. The open
    // files are needed several times after each stroke, so their keys are remembered.
    static std::mutex cacheMutex;
    static std::unordered_map<fs::path::string_type, std::string> cache;
    {
        std::lock_guard<std::mutex> lock(cacheMutex);
        if (auto it = cache.find(p.native()); it != cache.end()) {
            return it->second;
        }
    }

    std::error_code ec;
    fs::path norm = fs::weakly_canonical(p, ec);
    bool isExistingFile = false;
    if (ec) {
        norm = fs::absolute(p, ec);
        if (ec) {
            norm = p;
        }
    } else {
        isExistingFile = p.is_absolute() && fs::exists(norm, ec);
    }
    std::string key(char_cast(norm.lexically_normal().u8string()));
#ifdef _WIN32
    std::replace(key.begin(), key.end(), '\\', '/');
    key = toLowerAscii(key);
#endif
    if (isExistingFile) {
        constexpr size_t kMaxCacheSize = 1000;
        std::lock_guard<std::mutex> lock(cacheMutex);
        if (cache.size() >= kMaxCacheSize) {
            cache.clear();
        }
        cache.emplace(p.native(), key);
    }
    return key;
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
    const uint64_t hash = hashFile(p, sz);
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
    xoppThread_ = std::thread([this]() { xoppLoop(); });
    pdfThread_ = std::thread([this]() { pdfLoop(); });
}

AnnotatedPdfSync::~AnnotatedPdfSync() {
    {
        std::lock_guard<std::mutex> lock(mutex_);
        stop_ = true;
        ++flushCount_;
        for (auto& [key, entry]: pendingXopp_) {
            entry.wantedByFlush = flushCount_;
        }
    }
    cv_.notify_all();
    xoppThread_.join();
    pdfThread_.join();
    // Last resort for changes that could not be saved and that the user was not asked about
    for (const auto& [key, entry]: pendingXopp_) {
        saveConflictCopy(entry.req.snapshotDoc.get(), entry.req.xoppTarget);
    }
}

void AnnotatedPdfSync::setEventCallback(std::function<void(SyncEvent, const fs::path&)> cb) {
    std::lock_guard<std::mutex> lock(revMutex_);
    onEvent_ = std::move(cb);
}

void AnnotatedPdfSync::emitEvent(SyncEvent event, const fs::path& p) const {
    std::function<void(SyncEvent, const fs::path&)> cb;
    {
        std::lock_guard<std::mutex> lock(revMutex_);
        cb = onEvent_;
    }
    if (cb) {
        cb(event, p);
    }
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

void AnnotatedPdfSync::beginWrite(const fs::path& p) {
    if (p.empty()) {
        return;
    }
    const std::string key = canonicalizePathKey(p);
    std::lock_guard<std::mutex> lock(revMutex_);
    inFlightCounts_[key] += 1;
}

void AnnotatedPdfSync::endWrite(const fs::path& p) {
    if (p.empty()) {
        return;
    }
    const std::string key = canonicalizePathKey(p);
    std::lock_guard<std::mutex> lock(revMutex_);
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
        std::lock_guard<std::mutex> lock(mutex_);
        if (auto it = pendingXopp_.find(key);
            it != pendingXopp_.end() && !it->second.conflict && it->second.failures == 0) {
            return true;
        }
        if (pendingPdf_.count(key) != 0) {
            return true;
        }
    }
    return false;
}

SaveState AnnotatedPdfSync::getSaveState(const fs::path& xoppTarget) const {
    std::lock_guard<std::mutex> lock(mutex_);
    if (pendingXopp_.empty()) {
        return SaveState::SAVED;
    }
    auto it = pendingXopp_.find(canonicalizePathKey(xoppTarget));
    if (it == pendingXopp_.end()) {
        return SaveState::SAVED;
    }
    return it->second.conflict ? SaveState::CONFLICT : it->second.failures > 0 ? SaveState::FAILED : SaveState::PENDING;
}

void AnnotatedPdfSync::discardUnsaved(const fs::path& xoppTarget) {
    const std::string key = canonicalizePathKey(xoppTarget);
    std::unique_lock<std::mutex> lock(mutex_);
    for (auto it = pendingPdf_.begin(); it != pendingPdf_.end();) {
        it = canonicalizePathKey(it->second.req.xoppTarget) == key ? pendingPdf_.erase(it) : std::next(it);
    }
    doneCv_.wait(lock, [&]() { return key.empty() || (xoppInFlight_ != key && exportInFlight_ != key); });
    pendingXopp_.erase(key);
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
            auto& entry = pendingXopp_[canonicalizePathKey(xoppTarget)];
            entry.req = req;
            entry.retryAt = {};
        }
        if (!annotatedPdfTarget.empty()) {
            auto& entry = pendingPdf_[canonicalizePathKey(annotatedPdfTarget)];
            entry.req = std::move(req);
            entry.dueAt = std::chrono::steady_clock::now() + kPdfExportDebounce;
        }
    }
    cv_.notify_all();
}

void AnnotatedPdfSync::waitForXopp(std::unique_lock<std::mutex>& lock, const std::string& key) {
    ++flushCount_;
    for (auto& [k, entry]: pendingXopp_) {
        if (key.empty() || k == key) {
            entry.wantedByFlush = flushCount_;
        }
    }
    cv_.notify_all();
    doneCv_.wait(lock, [&]() {
        return (key.empty() ? xoppInFlight_.empty() : xoppInFlight_ != key) &&
               std::all_of(pendingXopp_.begin(), pendingXopp_.end(), [&](const auto& p) {
                   return (!key.empty() && p.first != key) || p.second.conflict ||
                          p.second.triedInFlush >= p.second.wantedByFlush;
               });
    });
}

void AnnotatedPdfSync::flushXopp(const fs::path& xoppTarget) {
    const std::string key = canonicalizePathKey(xoppTarget);
    if (key.empty()) {
        return;
    }
    std::unique_lock<std::mutex> lock(mutex_);
    waitForXopp(lock, key);
}

void AnnotatedPdfSync::flushAllXopp() {
    std::unique_lock<std::mutex> lock(mutex_);
    waitForXopp(lock, {});
}

bool AnnotatedPdfSync::flush() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (auto& [key, entry]: pendingPdf_) {
        entry.dueAt = {};
    }
    waitForXopp(lock, {});
    doneCv_.wait(lock, [this]() { return !exporting_ && pendingPdf_.empty(); });
    return pendingXopp_.empty();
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

void AnnotatedPdfSync::xoppLoop() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        const auto now = std::chrono::steady_clock::now();
        std::optional<std::chrono::steady_clock::time_point> wakeAt;
        std::optional<SyncRequest> job;
        std::string key;

        for (auto& [k, entry]: pendingXopp_) {
            if (entry.conflict) {
                continue;
            }
            if (entry.triedInFlush < entry.wantedByFlush || (!stop_ && now >= entry.retryAt)) {
                entry.triedInFlush = flushCount_;
                key = k;
                job = entry.req;
                break;
            }
            wakeAt = wakeAt ? std::min(*wakeAt, entry.retryAt) : entry.retryAt;
        }

        if (job) {
            xoppInFlight_ = key;
            lock.unlock();
            finishXopp(key, *job, writeXopp(*job));
            job.reset();
            lock.lock();
            xoppInFlight_.clear();
            doneCv_.notify_all();
            cv_.notify_all();  // The export of this file may start now
        } else if (stop_) {
            return;
        } else if (wakeAt) {
            cv_.wait_until(lock, *wakeAt);
        } else {
            cv_.wait(lock);
        }
    }
}

void AnnotatedPdfSync::pdfLoop() {
    std::unique_lock<std::mutex> lock(mutex_);
    for (;;) {
        const auto now = std::chrono::steady_clock::now();
        std::optional<std::chrono::steady_clock::time_point> wakeAt;
        std::optional<SyncRequest> job;

        for (auto it = pendingPdf_.begin(); it != pendingPdf_.end();) {
            const std::string xoppKey = canonicalizePathKey(it->second.req.xoppTarget);
            auto xopp = pendingXopp_.find(xoppKey);
            if (xopp != pendingXopp_.end() && xopp->second.conflict) {
                // Do not export changes that may still be dropped in favour of the file on disk
                xopp->second.exportWhenSaved = true;
                it = pendingPdf_.erase(it);
                doneCv_.notify_all();
                continue;
            }
            // The .xopp file comes first, unless it cannot be written
            const bool xoppWritten = xopp == pendingXopp_.end() || (xopp->second.failures > 0 && xoppInFlight_ != xoppKey);
            if (xoppWritten && (stop_ || now >= it->second.dueAt)) {
                job = std::move(it->second.req);
                pendingPdf_.erase(it);
                exportInFlight_ = xoppKey;
                exporting_ = true;
                break;
            }
            if (xoppWritten) {
                wakeAt = wakeAt ? std::min(*wakeAt, it->second.dueAt) : it->second.dueAt;
            }
            ++it;
        }

        if (job) {
            lock.unlock();
            const std::string pdfKey = canonicalizePathKey(job->annotatedPdfTarget);
            if (writeAnnotatedPdf(*job)) {
                failedExports_.erase(pdfKey);
            } else if (failedExports_.insert(pdfKey).second) {
                emitEvent(SyncEvent::EXPORT_FAILED, job->annotatedPdfTarget);
            }
            job.reset();
            lock.lock();
            exporting_ = false;
            exportInFlight_.clear();
            doneCv_.notify_all();
        } else if (stop_ && pendingPdf_.empty()) {
            return;
        } else if (wakeAt) {
            cv_.wait_until(lock, *wakeAt);
        } else {
            cv_.wait(lock);
        }
    }
}

void AnnotatedPdfSync::finishXopp(const std::string& key, const SyncRequest& req, SaveState result) {
    std::optional<SyncEvent> event;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        auto it = pendingXopp_.find(key);
        if (it == pendingXopp_.end()) {
            return;
        }
        PendingXopp& entry = it->second;
        if (result == SaveState::SAVED) {
            if (entry.failures > 0) {
                event = SyncEvent::SAVE_RECOVERED;
            }
            if (entry.req.seq == req.seq) {
                pendingXopp_.erase(it);
            } else {
                entry.failures = 0;  // There was another edit in the meantime
            }
        } else if (result == SaveState::CONFLICT) {
            entry.conflict = true;
            event = SyncEvent::CONFLICT;
        } else {
            if (entry.failures == 0) {
                event = SyncEvent::SAVE_FAILED;
            }
            ++entry.failures;
            entry.retryAt = std::chrono::steady_clock::now() + retryDelay(entry.failures);
        }
    }
    if (event) {
        emitEvent(*event, req.xoppTarget);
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

SaveState AnnotatedPdfSync::writeXopp(const SyncRequest& req) {
    try {
        SaveHandler saver;
        saver.prepareSave(req.snapshotDoc.get(), req.xoppTarget);
        return writePrepared(saver, req.xoppTarget, /*overwrite=*/false);
    } catch (const std::exception& e) {
        g_warning("AnnotatedPdfSync: .xopp exception: %s", e.what());
        return SaveState::FAILED;
    }
}

SaveState AnnotatedPdfSync::writePrepared(SaveHandler& saver, const fs::path& target, bool overwrite,
                                          std::string* error, ProgressListener* listener) {
    std::lock_guard<std::mutex> writeLock(writeMutex_);

    fs::path tmp = target;
    tmp += ".zournal.tmp";

    struct Guard {
        AnnotatedPdfSync* self;
        const SaveHandler& saver;
        const fs::path& target;
        const fs::path& tmp;
        bool replaced = false;
        Guard(AnnotatedPdfSync* self, const SaveHandler& saver, const fs::path& target, const fs::path& tmp):
                self(self), saver(saver), target(target), tmp(tmp) {
            self->beginWrite(target);
        }
        ~Guard() {
            if (!replaced) {
                std::error_code ec;
                fs::remove(tmp, ec);
                saver.removeAttachedImages(tmp);
            }
            self->endWrite(target);
        }
    } guard(this, saver, target, tmp);

    const std::string name(char_cast(target.u8string()));
    auto fail = [&](const std::string& reason) {
        g_warning("AnnotatedPdfSync: could not save %s: %s", name.c_str(), reason.c_str());
        if (error) {
            *error = reason;
        }
        return SaveState::FAILED;
    };

    // Conflict guard: if an external writer (e.g. LaTeX Workshop PDF Reader) created or modified .xopp
    // since our last load/write, do NOT silently clobber it — notify UI so user can reload (F5).
    auto checkTarget = [&]() {
        const DiskCheck check = overwrite ? DiskCheck::OK : checkDisk(target);
        if (check == DiskCheck::CHANGED) {
            g_warning("AnnotatedPdfSync: external edit detected on %s; refusing to overwrite it", name.c_str());
            return SaveState::CONFLICT;
        }
        return check == DiskCheck::OK ? SaveState::SAVED : fail("The existing file cannot be read");
    };

    try {
        if (auto check = checkTarget(); check != SaveState::SAVED) {
            return check;
        }
        saver.saveTo(tmp, listener);
        if (!saver.getErrorMessage().empty()) {
            return fail(saver.getErrorMessage());
        }
        // Remember what we wrote ourselves. Reading the file again after replacing it could pick up another program's write.
        auto written = computeFileRevision(tmp);
        if (!written) {
            return fail("The temporary file cannot be read");
        }
        if (auto check = checkTarget(); check != SaveState::SAVED) {
            return check;
        }
        if (!atomicReplaceFile(tmp, target)) {
            return fail("The file cannot be replaced. It may be open in another program.");
        }
        guard.replaced = true;
        written->seq = writeSeq_.fetch_add(1, std::memory_order_acq_rel) + 1;
        recordRevision(target, *written);
        return saver.moveAttachedImages(tmp, target) ? SaveState::SAVED :
                                                       fail("The background images cannot be replaced");
    } catch (const std::exception& e) {
        return fail(e.what());
    }
}

void AnnotatedPdfSync::markSaved(const fs::path& xoppTarget) {
    std::lock_guard<std::mutex> lock(mutex_);
    auto it = pendingXopp_.find(canonicalizePathKey(xoppTarget));
    if (it == pendingXopp_.end()) {
        return;
    }
    if (it->second.conflict) {
        if (it->second.exportWhenSaved) {
            const std::string pdfKey = canonicalizePathKey(it->second.req.annotatedPdfTarget);
            pendingPdf_.try_emplace(pdfKey, PendingPdf{std::move(it->second.req), {}});
        }
        pendingXopp_.erase(it);
    } else {
        it->second.retryAt = {};  // An older state may just be written, so write the latest one again
    }
    cv_.notify_all();
}

std::optional<fs::path> AnnotatedPdfSync::saveConflictCopy(const Document* doc, const fs::path& target,
                                                           std::string* error) {
    GDateTime* now = g_date_time_new_now_local();
    char* time = g_date_time_format(now, "%Y%m%d-%H%M%S");
    const std::string suffix = std::string(".conflict-") + time;
    g_free(time);
    g_date_time_unref(now);

    fs::path base = target;
    base.replace_extension();
    base += suffix;
    fs::path copy = fs::path(base) += ".xopp";
    std::error_code ec;
    for (int i = 2; fs::exists(copy, ec); ++i) {
        copy = (fs::path(base) += "-" + std::to_string(i)) += ".xopp";
    }

    try {
        SaveHandler saver;
        saver.prepareSave(doc, copy);
        if (writePrepared(saver, copy, /*overwrite=*/false, error) == SaveState::SAVED) {
            return copy;
        }
    } catch (const std::exception& e) {
        g_warning("AnnotatedPdfSync: could not save a copy: %s", e.what());
        if (error) {
            *error = e.what();
        }
    }
    return std::nullopt;
}

bool AnnotatedPdfSync::writeAnnotatedPdf(const SyncRequest& req) {
    if (req.annotatedPdfTarget.empty()) {
        return true;
    }
    struct InFlightGuard {
        AnnotatedPdfSync* self;
        fs::path path;
        explicit InFlightGuard(AnnotatedPdfSync* s, fs::path p): self(s), path(std::move(p)) {
            self->beginWrite(path);
        }
        ~InFlightGuard() { self->endWrite(path); }
    };
    InFlightGuard guard(this, req.annotatedPdfTarget);

    fs::path tmpPdf = req.annotatedPdfTarget;
    tmpPdf += ".zournal.tmp";
    struct TmpGuard {
        const fs::path& path;
        ~TmpGuard() {
            std::error_code ec;
            fs::remove(path, ec);
        }
    } tmpGuard{tmpPdf};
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
