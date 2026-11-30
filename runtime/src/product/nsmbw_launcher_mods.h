#pragma once

#include <windows.h>

#include <filesystem>
#include <string>

namespace nsmbw_launcher {

// The launcher's Riivolution mod menu (nsmbw_launcher_mods.cpp).

// One line for the setup window: how many mods are installed and which are on.
std::wstring ModsSummary();

// Opens the Mods window over `owner` and returns when it is closed. Changes are saved as they are
// made: enabled mods go to Config.toml's [paths] overlay_roots (first = highest priority), option
// choices to each mod's riivolution/config/<game ID>.xml, the file Riivolution itself keeps them in.
void RunModsWindow(HWND owner, float scale, HFONT font);

// Installs and enables the mod in `picked` (the folder holding riivolution\*.xml, or one above it)
// without asking anything: the NSMBW_SETUP_MOD=<folder> script hook. Returns false on failure.
bool AddModScripted(const std::filesystem::path& picked);

}  // namespace nsmbw_launcher
