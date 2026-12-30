#pragma once

// The last lines of a crash log, and the warning about mods that change game code (2026-12-30).
// See nsmbw_crash_summary.cpp.
namespace nsmbw_crash_summary {

// Call once, after the mods' files and memory patches are applied (their names and the number of
// skipped code parts are read here, so that nothing has to be looked up while crashing).
void Prepare();

// Prints the summary to stderr, once per run however many crash paths reach it.
void Print() noexcept;

// Tells the player that an enabled mod changes game code, which this port leaves out, so the game may
// crash. Shown once per set of mods. False: the player chose not to start.
bool ConfirmModsWithSkippedCode();

}  // namespace nsmbw_crash_summary
