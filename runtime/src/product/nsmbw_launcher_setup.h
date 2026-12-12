#pragma once

#include <filesystem>
#include <string>

namespace nsmbw_launcher {

// Makes sure Config.toml's [paths] dvd_root names an extracted disc of a version this build
// supports. Shows the setup window when it does not, or when `showWindow` is set (Shift held at
// start). Returns the game version tag to load ("P1"), or an empty string when the player quit.
std::wstring EnsureSetup(bool showWindow, const std::filesystem::path& disc);

// Runs a command line without a console window, showing a small "please wait" window with `text`
// until it ends. Returns its exit code, or -1 if it could not start.
int RunWithWaitWindow(std::wstring cmd, const wchar_t* text, bool cancellable = false);

}  // namespace nsmbw_launcher
