/*
 * Xournal++
 *
 * The main application
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2
 */

#include "control/CrashHandler.h"  // for installCrashHandlers
#include "control/XournalMain.h"   // for run
#include "util/StartupTrace.h"     // for mark

#ifdef __APPLE__
#include "osx/setup-env.h"
#endif

#ifdef _WIN32
#include <cstdlib>
#include <filesystem>
#include <thread>  // for jthread

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shobjidl.h>

#include "win32/console.h"

namespace {
void setupZournalPortableIdentityAndProfile() {
    // Explicit AppUserModelID ensures crisp Start Menu / taskbar grouping as Zournal++
    SetCurrentProcessExplicitAppUserModelID(L"Paz.ZournalPP");

    // Self-isolate portable-profile/ when launched directly (Start Menu / Desktop / Open With)
    const wchar_t* existingXdg = _wgetenv(L"XDG_CONFIG_HOME");
    if (existingXdg && *existingXdg) {
        return;
    }

    wchar_t exeBuf[MAX_PATH * 4]{};
    DWORD len = GetModuleFileNameW(nullptr, exeBuf, static_cast<DWORD>(std::size(exeBuf)));
    if (len == 0 || len >= std::size(exeBuf)) {
        return;
    }

    namespace fs = std::filesystem;
    fs::path dir = fs::path(exeBuf).parent_path();
    fs::path profileRoot;
    for (int i = 0; i < 4 && !dir.empty(); ++i) {
        std::error_code ec;
        fs::path candidate = dir / L"portable-profile";
        if (fs::is_directory(candidate, ec)) {
            profileRoot = candidate;
            break;
        }
        fs::path parent = dir.parent_path();
        if (parent == dir) {
            break;
        }
        dir = std::move(parent);
    }

    if (profileRoot.empty()) {
        return;
    }

    std::error_code ec;
    fs::path configDir = profileRoot / L"config";
    fs::path dataDir = profileRoot / L"data";
    fs::path cacheDir = profileRoot / L"cache";
    fs::create_directories(configDir, ec);
    fs::create_directories(dataDir, ec);
    fs::create_directories(cacheDir, ec);

    _wputenv_s(L"XDG_CONFIG_HOME", configDir.c_str());
    _wputenv_s(L"XDG_DATA_HOME", dataDir.c_str());
    _wputenv_s(L"XDG_CACHE_HOME", cacheDir.c_str());
    _wputenv_s(L"LOCALAPPDATA", profileRoot.c_str());
    _wputenv_s(L"APPDATA", configDir.c_str());
}
}  // namespace
#endif

auto main(int argc, char* argv[]) -> int {
    zournal::startup::mark("libraries loaded");
#ifdef _WIN32
    setupZournalPortableIdentityAndProfile();

    // Attach to the console here. Otherwise, gspawn-win32-helper will create annoying console popups,
    // e.g. in the LaTeX tool after every change in the formula
    // This needs a helper process and waits for it, so it does not hold up the program start.
    std::jthread consoleThread(attachConsole);
    zournal::startup::mark("profile");
#endif

    // init crash handler
    installCrashHandlers();

#ifdef DEV_CALL_LOG
    Log::initlog();
#endif

#ifdef _WIN32
    // Switch to the FontConfig backend for Pango - See #3371
    _putenv_s("PANGOCAIRO_BACKEND", "fc");
#endif

#ifdef __APPLE__
    // Setup the environment variables, in particular so that the pixbuf loaders are found
    setupEnvironment();
#endif

    // Use this two line to test the crash handler...
    // int* crash = nullptr;
    // *crash = 0;

    int result = XournalMain::run(argc, argv);

#ifdef DEV_CALL_LOG
    Log::closelog();
#endif

    return result;
}
