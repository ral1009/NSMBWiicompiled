// Riivolution overlay loading: host-IO shim around hle/riivolution_contract.h. Discovers DVD
// overlay roots (Config.toml/CLI/recomp mod manifest), parses each root's XML, applies option
// selections, and exposes the resulting disc mappings (dvd.cpp) and savegame redirect (nand_fs.cpp).
//
// SPDX-License-Identifier: GPL-2.0-or-later

#pragma once

#include <filesystem>
#include <optional>
#include <string>
#include <cstdint>
#include <vector>

namespace RuntimeRiivolution {

struct Mapping {
    enum class Kind {
        File,         // discPath is a file path
        Folder,       // discPath is a directory prefix
        FolderByName, // no disc path: replace disc files matching by filename
        FileByName,   // disc path without a leading '/': the first disc file with that name
    };

    Kind kind = Kind::File;
    std::string discPath;
    std::filesystem::path hostPath;
    bool recursive = true;
    // Riivolution 'create': when false, only files already present on the disc
    // may be replaced; nothing new is added.
    bool create = false;
    // <file> partial patches (Dolphin ApplyPatchToFile): write `length` bytes (0 = the rest) of the
    // external file from `fileOffset` at `offset` of the disc file; `resize` makes the file end at
    // the patch's end (it can shrink), otherwise it only grows. All zero + resize = whole replacement.
    uint32_t offset = 0;
    uint32_t fileOffset = 0;
    uint32_t length = 0;
    bool resize = true;
    bool IsPartial() const { return offset != 0 || fileOffset != 0 || length != 0 || !resize; }
};

// One <memory> patch, its value already read (hex text or valuefile).
struct MemoryWrite {
    uint32_t address = 0;           // offset | 0x80000000; unused for search patches
    std::vector<uint8_t> value;
    std::vector<uint8_t> original;  // must match before writing; for search, the pattern
    bool search = false;
    uint32_t align = 1;
    bool ocarina = false;           // a code hook: never applied
};

struct PatchSet {
    // In Dolphin's application order (per active patch: files, then folders);
    // a later mapping for the same disc path wins.
    std::vector<Mapping> mappings;
    uint32_t skippedExternals = 0; // externals that do not exist on the host
    std::vector<MemoryWrite> memoryWrites;
};

struct Overlay {
    std::filesystem::path root;
    // nullopt: the root carries no Riivolution XML and is a plain disc-shaped
    // overlay directory.
    std::optional<PatchSet> patches;
    // What players call it: the first options section of its first XML ("Primm Pack"), else the
    // folder name. The launcher's Mods window uses the same rule.
    std::string displayName;
};

struct SaveRedirect {
    std::filesystem::path hostDirectory;
    bool clone = false;
};

// Discovered overlay roots in precedence order (highest priority first), each
// with its active Riivolution mappings. Loaded once, thread-safe.
const std::vector<Overlay>& Overlays();

// The active <savegame> redirect from the highest-priority overlay that has
// one, resolved to a host directory (Dolphin semantics: the whole NAND
// /title/<id>/data directory is redirected there).
const std::optional<SaveRedirect>& GetSaveRedirect();

// Applies the active mods' <memory> patches that write data: low memory and the DOL's data and BSS
// sections (from /sys/main.dol's header). Writes that reach code, ocarina hooks, and writes outside
// the DOL are skipped and logged; translated code never reads its own instructions, so a code patch
// cannot take effect. Call once after DVDInit and before the guest entry point (the time Riivolution
// applies them on a Wii: after the DOL is loaded, before it runs). Returns the number applied.
size_t ApplyMemoryPatches();

// For the options menu: the enabled mods' names (highest priority first) and how many of their
// parts were left out because they change game code (memory patches to code, .rel/.dol files).
std::vector<std::string> ActiveModNames();
size_t SkippedCodeParts();
void NoteSkippedCodePart();  // dvd.cpp: an overlay .rel/.dol file was skipped

} // namespace RuntimeRiivolution
