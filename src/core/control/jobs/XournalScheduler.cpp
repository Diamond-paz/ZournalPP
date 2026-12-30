#include "XournalScheduler.h"

#include <algorithm>      // for stable_partition
#include <array>          // for array
#include <deque>          // for _Deque_iterator, deque, operator!=
#include <functional>     // for function
#include <mutex>          // for lock_guard
#include <string>         // for string
#include <unordered_set>  // for unordered_set

#include "control/jobs/Scheduler.h"  // for JOB_PRIORITY_URGENT, JOB_PRIORIT...

#include "PreviewJob.h"  // for PreviewJob
#include "RenderJob.h"   // for RenderJob

class SidebarPreviewBaseEntry;
class XojPageView;

XournalScheduler::XournalScheduler() { this->name = "XournalScheduler"; }

XournalScheduler::~XournalScheduler() = default;

void XournalScheduler::removeSidebar(SidebarPreviewBaseEntry* preview) {
    removeSource(preview, JOB_TYPE_PREVIEW, JOB_PRIORITY_HIGH);
}

void XournalScheduler::removePage(XojPageView* view) { removeSource(view, JOB_TYPE_RENDER, JOB_PRIORITY_URGENT); }

void XournalScheduler::removeAllJobs() {
    // Only PREVIEW and RENDER jobs; we aren't responsible for other types of jobs.
    removeJobs([](Job& job) { return job.getType() == JOB_TYPE_PREVIEW || job.getType() == JOB_TYPE_RENDER; });
}

void XournalScheduler::removeRenderJobs() { removeRenderJobsExcept({}); }

void XournalScheduler::removeRenderJobsExcept(const std::unordered_set<const XojPageView*>& pages) {
    removeJobs([&](Job& job) {
        return job.getType() == JOB_TYPE_RENDER && !pages.contains(static_cast<const XojPageView*>(job.getSource()));
    });
}

void XournalScheduler::renderFirst(const std::unordered_set<const XojPageView*>& pages) {
    std::lock_guard lock{this->jobQueueMutex};
    std::ranges::stable_partition(*this->jobQueue[JOB_PRIORITY_URGENT], [&](Job* job) {
        return job->getType() == JOB_TYPE_RENDER && pages.contains(static_cast<const XojPageView*>(job->getSource()));
    });
}

void XournalScheduler::removeJobs(const std::function<bool(Job&)>& shouldRemove) {
    std::lock_guard lock{this->jobQueueMutex};

    for (size_t priority = JOB_PRIORITY_URGENT; priority < JOB_N_PRIORITIES; priority++) {
        std::deque<Job*>& queue = *this->jobQueue[priority];
        auto it = queue.begin();

        while (it != queue.end()) {
            Job* job = *it;

            if (shouldRemove(*job)) {
                job->deleteJob();

                it = queue.erase(it);

                job->unref();
                job = nullptr;
            } else {
                ++it;
            }
        }
    }
}

void XournalScheduler::removeSource(void* source, JobType type, JobPriority priority) {
    std::unique_lock lock{this->jobQueueMutex};
    std::deque<Job*>& queue = *this->jobQueue[priority];

    auto it = queue.begin();

    while (it != queue.end()) {
        Job* job = *it;

        if (job->getType() == type && job->getSource() == source) {
            it = queue.erase(it);

            job->deleteJob();
            job->unref();
            job = nullptr;
        } else {
            ++it;
        }
    }

    // The source may be deleted next, so wait if it is in use. Jobs for other sources do not matter: waiting for them
    // once per page or thumbnail would block the window for as long as it takes to render pages.
    this->jobDoneCond.wait(lock, [&]() {
        return !this->runningJob || this->runningJob->getType() != type || this->runningJob->getSource() != source;
    });
}

auto XournalScheduler::existsSource(void* source, JobType type, JobPriority priority) -> bool {
    bool exists = false;
    std::lock_guard lock{this->jobQueueMutex};

    for (Job* job: *this->jobQueue[priority]) {
        if (job->getType() == type && job->getSource() == source) {
            exists = true;
            break;
        }
    }

    return exists;
}

bool XournalScheduler::hasRenderJob(XojPageView* view) {
    {
        std::lock_guard lock{this->jobQueueMutex};
        if (this->runningJob && this->runningJob->getType() == JOB_TYPE_RENDER &&
            this->runningJob->getSource() == view) {
            return true;
        }
    }
    return existsSource(view, JOB_TYPE_RENDER, JOB_PRIORITY_URGENT);
}

void XournalScheduler::addRepaintSidebar(SidebarPreviewBaseEntry* preview) {
    if (existsSource(preview, JOB_TYPE_PREVIEW, JOB_PRIORITY_HIGH)) {
        return;
    }

    auto* job = new PreviewJob(preview);
    addJob(job, JOB_PRIORITY_HIGH);
    job->unref();
}

void XournalScheduler::addRerenderPage(XojPageView* view) {
    if (existsSource(view, JOB_TYPE_RENDER, JOB_PRIORITY_URGENT)) {
        return;
    }

    auto* job = new RenderJob(view);
    addJob(job, JOB_PRIORITY_URGENT);
    job->unref();
}
