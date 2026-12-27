#include "EditorLauncher.h"

#include <algorithm>
#include <array>

#include <glib.h>

#include "util/PathUtil.h"
#include "util/utf8_view.h"

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
// After windows.h
#include <knownfolders.h>
#include <shlobj.h>
#include <tlhelp32.h>
#include <userenv.h>
#endif

namespace zournal {

#ifdef _WIN32

namespace {

struct Editor {
    const wchar_t* exe;
    const wchar_t* command;  ///< Command line script in the "bin" folder next to the program
    const wchar_t* folder;   ///< Installation folder
    const wchar_t* data;     ///< Settings folder in the real APPDATA
};

constexpr std::array<Editor, 2> EDITORS{{
        {L"Code.exe", L"code.cmd", L"Microsoft VS Code", L"Code"},
        {L"Antigravity IDE.exe", L"antigravity-ide.cmd", L"Antigravity IDE", L"Antigravity IDE"},
}};

/// Environment block of the current user as Windows builds it at logon
class UserEnvironmentBlock {
public:
    UserEnvironmentBlock() {
        HANDLE token = nullptr;
        if (!OpenProcessToken(GetCurrentProcess(), TOKEN_QUERY | TOKEN_DUPLICATE, &token)) {
            return;
        }
        if (!CreateEnvironmentBlock(&block, token, FALSE)) {
            block = nullptr;
        }
        CloseHandle(token);
    }
    ~UserEnvironmentBlock() {
        if (block) {
            DestroyEnvironmentBlock(block);
        }
    }
    UserEnvironmentBlock(const UserEnvironmentBlock&) = delete;
    UserEnvironmentBlock& operator=(const UserEnvironmentBlock&) = delete;

    void* get() const { return block; }

    template <class F>
    void forEach(F f) const {
        for (auto* entry = static_cast<const wchar_t*>(block); entry && *entry; entry += wcslen(entry) + 1) {
            f(std::wstring(entry));
        }
    }

    std::wstring value(const std::wstring& name) const {
        std::wstring result;
        forEach([&](const std::wstring& entry) {
            if (entry.size() > name.size() && entry[name.size()] == L'=' &&
                _wcsnicmp(entry.c_str(), name.c_str(), name.size()) == 0) {
                result = entry.substr(name.size() + 1);
            }
        });
        return result;
    }

private:
    void* block = nullptr;
};

/// Unlike the environment variables, known folders are not affected by the portable profile
fs::path knownFolder(REFKNOWNFOLDERID id) {
    PWSTR dir = nullptr;
    fs::path result;
    if (SUCCEEDED(SHGetKnownFolderPath(id, KF_FLAG_DONT_VERIFY, nullptr, &dir))) {
        result = dir;
    }
    CoTaskMemFree(dir);
    return result;
}

std::optional<fs::path> findEditor(const Editor& editor, const UserEnvironmentBlock& env) {
    std::vector<fs::path> candidates;
    std::array<wchar_t, 4 * MAX_PATH> found{};
    const auto length = SearchPathW(env.value(L"PATH").c_str(), editor.command, nullptr,
                                    static_cast<DWORD>(found.size()), found.data(), nullptr);
    if (length > 0 && length < found.size()) {
        candidates.push_back(fs::path(found.data()).parent_path().parent_path() / editor.exe);
    }
    candidates.push_back(knownFolder(FOLDERID_UserProgramFiles) / editor.folder / editor.exe);
    candidates.push_back(knownFolder(FOLDERID_ProgramFiles) / editor.folder / editor.exe);
    for (const auto& path: candidates) {
        std::error_code ec;
        if (fs::is_regular_file(path, ec)) {
            return path;
        }
    }
    return std::nullopt;
}

bool isRunning(const wchar_t* exe) {
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) {
        return false;
    }
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    bool found = false;
    for (BOOL more = Process32FirstW(snapshot, &entry); more && !found; more = Process32NextW(snapshot, &entry)) {
        found = _wcsicmp(entry.szExeFile, exe) == 0;
    }
    CloseHandle(snapshot);
    return found;
}

fs::file_time_type lastUsed(const Editor& editor) {
    std::error_code ec;
    const auto time = fs::last_write_time(
            knownFolder(FOLDERID_RoamingAppData) / editor.data / L"User" / L"globalStorage" / L"state.vscdb", ec);
    return ec ? fs::file_time_type::min() : time;
}

}  // namespace

std::optional<std::vector<std::string>> userEnvironment() {
    UserEnvironmentBlock env;
    if (!env.get()) {
        return std::nullopt;
    }
    std::vector<std::string> result;
    env.forEach([&](const std::wstring& entry) {
        if (gchar* utf8 = g_utf16_to_utf8(reinterpret_cast<const gunichar2*>(entry.c_str()), -1, nullptr, nullptr,
                                          nullptr)) {
            result.emplace_back(utf8);
            g_free(utf8);
        }
    });
    return result;
}

bool launchForUser(const fs::path& exe, const std::vector<std::wstring>& args) {
    UserEnvironmentBlock env;
    if (!env.get()) {
        return false;
    }
    std::wstring commandLine = L"\"" + exe.wstring() + L"\"";
    for (const auto& arg: args) {
        commandLine += L" \"" + arg + L"\"";  // File names cannot contain quotes
    }
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    // Not our working directory, which would stay in use for as long as the program runs
    const std::wstring directory = exe.parent_path().wstring();
    if (!CreateProcessW(exe.c_str(), commandLine.data(), nullptr, nullptr, FALSE,
                        CREATE_UNICODE_ENVIRONMENT | DETACHED_PROCESS | CREATE_NEW_PROCESS_GROUP, env.get(),
                        directory.c_str(), &startup, &process)) {
        return false;
    }
    AllowSetForegroundWindow(process.dwProcessId);
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return true;
}

bool openInEditor(const fs::path& file, int line, int column) {
    UserEnvironmentBlock env;
    struct Candidate {
        fs::path exe;
        bool running;
        fs::file_time_type used;
    };
    std::vector<Candidate> candidates;
    for (const auto& editor: EDITORS) {
        if (auto exe = findEditor(editor, env)) {
            candidates.push_back({std::move(*exe), isRunning(editor.exe), lastUsed(editor)});
        }
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Candidate& a, const Candidate& b) {
        return a.running != b.running ? a.running : a.used > b.used;
    });

    std::wstring position = fs::path(file).lexically_normal().make_preferred().wstring() + L":" + std::to_wstring(line);
    if (column > 0) {
        position += L":" + std::to_wstring(column);
    }
    return std::any_of(candidates.begin(), candidates.end(), [&](const Candidate& editor) {
        return launchForUser(editor.exe, {L"--reuse-window", L"--goto", position});
    });
}

#else

std::optional<std::vector<std::string>> userEnvironment() {
    std::vector<std::string> result;
    gchar** env = g_get_environ();
    for (gchar** entry = env; entry && *entry; ++entry) {
        result.emplace_back(*entry);
    }
    g_strfreev(env);
    return result;
}

bool openInEditor(const fs::path& file, int line, int column) {
    std::string position = std::string(char_cast(file.u8string())) + ":" + std::to_string(line);
    if (column > 0) {
        position += ":" + std::to_string(column);
    }
    for (const char* command: {"code", "antigravity-ide"}) {
        gchar* argv[] = {const_cast<gchar*>(command), const_cast<gchar*>("--reuse-window"),
                         const_cast<gchar*>("--goto"), position.data(), nullptr};
        if (g_spawn_async(nullptr, argv, nullptr, G_SPAWN_SEARCH_PATH, nullptr, nullptr, nullptr, nullptr)) {
            return true;
        }
    }
    return false;
}

#endif

}  // namespace zournal
