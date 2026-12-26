/*
 * Xournal++
 *
 * A job which saves a Document
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <functional>
#include <string>  // for string

#include "BlockingJob.h"  // for BlockingJob

class Control;


class SaveJob: public BlockingJob {
public:
    /// @param overwrite Replace the file even if another program has created or changed it
    SaveJob(Control* control, std::function<void(bool)> = [](bool) {}, bool overwrite = false);

protected:
    ~SaveJob() override;

public:
    void run() override;

    bool save();

    static void updatePreview(Control* control);

protected:
    void afterRun() override;

private:
    std::string lastError;
    bool overwrite;
    bool conflict = false;
    /// Called after saving, with boolean parameter true on success, false on failure (error)
    std::function<void(bool)> callback;
};
