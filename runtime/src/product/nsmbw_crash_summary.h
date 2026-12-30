#pragma once

#include <string_view>

// The last lines of a crash log, and the warning about mods that change game code (2026-12-30).
// See nsmbw_crash_summary.cpp.
namespace nsmbw_crash_summary {

// Call once, after the mods' files and memory patches are applied (their names and the number of
// skipped code parts are read here, so that nothing has to be looked up while crashing).
void Prepare();

// The end of every crash path: prints the summary to stderr, then shows the player a window saying what
// went wrong, and returns when it is closed. Only the first call of a run does anything. `category` and
// `details` are the runtime's own words; empty when only the log knows.
void Report(std::string_view category, std::string_view details) noexcept;

// Takes over std::terminate (uncaught exceptions) and SIGABRT, and on Windows native faults.
void InstallHandlers();

// The game looked for a screen file (layout, animation, picture) in an open archive and it was not there.
void NoteMissingFile(const char* name) noexcept;

// Tells the player that an enabled mod changes game code, which this port leaves out, so the game may
// crash. Shown once per set of mods. False: the player chose not to start.
bool ConfirmModsWithSkippedCode();

}  // namespace nsmbw_crash_summary
