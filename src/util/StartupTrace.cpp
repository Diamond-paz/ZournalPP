#include "util/StartupTrace.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>

#ifdef _WIN32
#include <windows.h>
#endif

namespace zournal::startup {

namespace {
double millisecondsSinceProcessStart() {
#ifdef _WIN32
    FILETIME created{}, ignored{}, now{};
    GetProcessTimes(GetCurrentProcess(), &created, &ignored, &ignored, &ignored);
    GetSystemTimePreciseAsFileTime(&now);
    auto ticks = [](const FILETIME& t) { return (static_cast<long long>(t.dwHighDateTime) << 32) | t.dwLowDateTime; };
    return static_cast<double>(ticks(now) - ticks(created)) / 1e4;
#else
    using Clock = std::chrono::steady_clock;
    static const auto start = Clock::now();
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
#endif
}
}  // namespace

void mark(const char* finishedPhase) {
    static std::FILE* const file = [] {
        const char* path = std::getenv("ZOURNAL_STARTUP_TRACE");
        return path && *path ? std::fopen(path, "a") : nullptr;
    }();
    if (!file) {
        return;
    }
    static double last = 0;
    const double now = millisecondsSinceProcessStart();
    std::fprintf(file, "%8.1f %8.1f  %s\n", now, now - last, finishedPhase);
    std::fflush(file);
    last = now;
}

}  // namespace zournal::startup
