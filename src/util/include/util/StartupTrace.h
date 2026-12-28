/*
 * Zournal++ (Xournal++ fork)
 *
 * Measures how long the phases of the program start take.
 */

#pragma once

namespace zournal::startup {

/**
 * Note that a phase of the program start is over. If the environment variable ZOURNAL_STARTUP_TRACE names a file, a
 * line with the time since the process was created and the time since the last call is added to it. Does nothing
 * otherwise. To be called by the main thread only.
 */
void mark(const char* finishedPhase);

}  // namespace zournal::startup
