/*
 * Xournal++
 *
 * Zournal++: opens source files in the user's code editor.
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <optional>
#include <string>
#include <vector>

#include "filesystem.h"

namespace zournal {

/**
 * The environment the user's own programs run with, as UTF-8 "NAME=value" entries. Zournal++ redirects APPDATA and
 * others to its portable profile; a program started with that would not find its settings.
 */
std::optional<std::vector<std::string>> userEnvironment();

/**
 * Opens the file at the given position (line and column count from 1, column 0 means none) in VS Code or Antigravity:
 * the one that is running, else the one that was used last.
 * @return false if no editor could be started
 */
bool openInEditor(const fs::path& file, int line, int column);

#ifdef _WIN32
/// Starts a program with the user's own environment, independent of this process.
bool launchForUser(const fs::path& exe, const std::vector<std::wstring>& args);
#endif

}  // namespace zournal
