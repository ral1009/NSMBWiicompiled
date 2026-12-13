#pragma once

#include <filesystem>
#include <string>

namespace nsmbw_launcher {

// Makes sure Config.toml's [paths] dvd_root names an extracted disc of a version this build
// supports. Shows the setup window when it does not, or when `showWindow` is set (Shift held at
// start). Returns the game version tag to load ("P1"), or an empty string when the player quit.
std::wstring EnsureSetup(bool showWindow, const std::filesystem::path& disc);

// `NSMBWCompiled.exe --prepare [--game=<disc image>]`: the setup step of RecompLauncher
// (recomplauncher.json at the repo root). Extracts the image into disc\ next to the exe, the fixed
// place recomplauncher.json's "done" check looks at, with no window or message box: it prints
// "progress <0-1> <text>" lines and, for a disc this build can't play, "wrong-input game <reason>".
// `image` may be empty when the disc is already extracted. Returns the process's exit code.
// (The setup window and --disc use the per-image import in the user-data folder instead.)
int RunPrepare(const std::wstring& image);

// Runs a command line without a console window, showing a small "please wait" window with `text`
// until it ends. Returns its exit code, or -1 if it could not start.
int RunWithWaitWindow(std::wstring cmd, const wchar_t* text, bool cancellable = false);

}  // namespace nsmbw_launcher
