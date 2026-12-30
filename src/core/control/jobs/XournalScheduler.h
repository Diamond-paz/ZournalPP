/*
 * Xournal++
 *
 * A scheduler for Xournal background tasks
 *
 * Some code from Evince project
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>     // for function
#include <unordered_set>  // for unordered_set

#include "control/jobs/Job.h"  // for JobType

#include "Scheduler.h"  // for JobPriority, Scheduler

class SidebarPreviewBaseEntry;
class XojPageView;

class XournalScheduler: public Scheduler {
public:
    XournalScheduler();
    ~XournalScheduler() override;

public:
    /**
     * Remove source, e.g. if a page is removed they don't need to repaint.
     * Blocks while a job that uses the source is running.
     */
    void removeSidebar(SidebarPreviewBaseEntry* preview);
    void removePage(XojPageView* view);

    /**
     * Removes all PreviewJob%s / RenderJob%s scheduled to be run
     */
    void removeAllJobs();

    /**
     * Removes all RenderJob%s scheduled to be run
     */
    void removeRenderJobs();

    /**
     * Removes the RenderJob%s of all other pages. Does not wait if one of them is running.
     */
    void removeRenderJobsExcept(const std::unordered_set<const XojPageView*>& pages);

    /**
     * Runs the waiting RenderJob%s of these pages before all others
     */
    void renderFirst(const std::unordered_set<const XojPageView*>& pages);

    void addRepaintSidebar(SidebarPreviewBaseEntry* preview);
    void addRerenderPage(XojPageView* view);

    /**
     * @return whether a RenderJob for this page is running or scheduled to be run
     */
    bool hasRenderJob(XojPageView* view);

private:
    void removeJobs(const std::function<bool(Job&)>& shouldRemove);

    /**
     * Remove source, e.g. if a page is removed they don't need to repaint
     */
    void removeSource(void* source, JobType type, JobPriority priority);

    bool existsSource(void* source, JobType type, JobPriority priority);

private:
};
