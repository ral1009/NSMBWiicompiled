#pragma once

// The installed Riivolution mods and their settings, shared by the launcher's Mods window
// (nsmbw_launcher_mods.cpp) and the in-game Mods menu (nsmbw_options_menu.cpp). It only reads and
// writes the two places the game takes mods from at startup (hle/storage/riivolution.cpp):
// Config.toml's [paths] overlay_roots (enabled mods, first = highest priority) and each mod's
// riivolution/config/<first 4 letters of the game ID>.xml (option choices, Riivolution's own file).
// Changes made while the game runs apply after a restart: the game reads both once, at DVDInit.

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace nsmbw_mod_config {

struct ModOption {
    std::string id;       // the key in the config XML: the option's id, or section name + option name
    std::string label;    // "Section: Option"
    std::string name;     // "Option"
    std::vector<std::string> choices;
    uint32_t choice = 0;  // 0 = off, else 1-based
};

struct Mod {
    std::filesystem::path root;  // the SD-card-like folder holding riivolution/*.xml
    std::string configValue;     // how overlay_roots names it
    std::string name;            // UTF-8: its first options section ("Primm Pack"), else the folder name
    bool enabled = false;
    bool managed = false;        // inside <user data>/mods, so removing it deletes our copy
    bool missing = false;        // listed in overlay_roots but not there
    bool forThisGame = false;    // at least one XML accepts this disc's game ID
    bool namedBySection = false;
    size_t xmlCount = 0;
    size_t memoryPatches = 0;
    size_t codeFiles = 0;        // .rel / .rel.LZ / .dol files: never used
    std::vector<ModOption> options;
};

// The configured disc's game ID ("SMNP01"), from sys/boot.bin.
std::string GameId();
// <user data>/mods
std::filesystem::path ModsDir();
// The file option choices are kept in.
std::filesystem::path ConfigXmlPath(const std::filesystem::path& root);
// For comparing two paths to the same folder.
std::string Comparable(const std::filesystem::path& p);
// Whether `root` holds riivolution/*.xml.
bool HasRiivolutionXml(const std::filesystem::path& root);

// Reads one mod's XMLs and current choices into `mod` (root must be set).
void Inspect(Mod& mod);
// Enabled mods in priority order, then the other installed ones by name.
std::vector<Mod> LoadMods();
// Writes overlay_roots from the enabled mods, in list order.
bool SaveEnabled(const std::vector<Mod>& mods);
// Writes the mod's option choices.
bool SaveChoices(const Mod& mod);

}  // namespace nsmbw_mod_config
