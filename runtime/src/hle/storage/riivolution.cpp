// Riivolution overlay loading (host-IO shim). See riivolution.h.
//
// Ported behavior from Dolphin Emulator's DiscIO/RiivolutionParser and
// RiivolutionPatcher (https://github.com/dolphin-emu/dolphin).
// Copyright 2021 Dolphin Emulator Project
// SPDX-License-Identifier: GPL-2.0-or-later

#include "hle/storage/riivolution.h"

#include "hle/riivolution_contract.h"
#include "dvd_generated_files.h"
#include "hle/runtime_parse_helpers.h"
#include "memory.h"
#include "nand_path.h"
#include "recomp_mod_loader.h"
#include "runtime_config.h"
#include "runtime_log.h"
#include "runtime_product.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;

namespace {

struct RiivoState {
    std::vector<RuntimeRiivolution::Overlay> overlays;
    std::optional<RuntimeRiivolution::SaveRedirect> saveRedirect;
};

std::once_flag g_riivoOnce;
RiivoState g_riivoState;

// Parts of the enabled mods left out because they change game code (see SkippedCodeParts).
std::atomic<size_t> g_skippedCodeParts{0};
void NoteSkippedCodePartImpl() { g_skippedCodeParts.fetch_add(1, std::memory_order_relaxed); }

std::optional<std::string> RiivoReadFile(const fs::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream.is_open()) {
        return std::nullopt;
    }
    std::ostringstream buffer;
    buffer << stream.rdbuf();
    return buffer.str();
}

// Six-character game ID ("RMCP01") from guest low memory, with the same RMCP
// fallback the rest of the storage HLE uses for boots that have not written
// the disc header yet.
std::string RiivoGameId() {
    const uint32_t code = RuntimeHle::CurrentGameCode(0x524D4350u); // "RMCP"
    std::string id(6, '\0');
    id[0] = static_cast<char>((code >> 24) & 0xffu);
    id[1] = static_cast<char>((code >> 16) & 0xffu);
    id[2] = static_cast<char>((code >> 8) & 0xffu);
    id[3] = static_cast<char>(code & 0xffu);

    uint16_t maker = 0;
    if (Memory::Contains(0x80000004u, 2u)) {
        maker = Memory::Read16(0x80000004u);
    }
    const char makerHi = static_cast<char>((maker >> 8) & 0xffu);
    const char makerLo = static_cast<char>(maker & 0xffu);
    if (std::isalnum(static_cast<unsigned char>(makerHi)) &&
        std::isalnum(static_cast<unsigned char>(makerLo))) {
        id[4] = makerHi;
        id[5] = makerLo;
    } else {
        id[4] = '0';
        id[5] = '1';
    }
    return id;
}

// Every narrow path string here is UTF-8, including the ones the XML halves of
// resolved paths are concatenated with.
using RuntimeConfigFile::PathFromUtf8;
using RuntimeConfigFile::PathToUtf8;

std::string RiivoGenericText(const fs::path& path) {
    const std::u8string text = path.generic_u8string();
    return std::string(text.begin(), text.end());
}

std::string RiivoComparablePath(const fs::path& path) {
    std::string text = RiivoGenericText(path.lexically_normal());
#ifdef _WIN32
    RuntimeHle::LowerInPlace(text);
#endif
    return text;
}

void RiivoAddRoot(std::vector<RuntimeRiivolution::Overlay>& overlays, fs::path root,
                  const char* source) {
    std::error_code ec;
    if (!fs::is_directory(root, ec)) {
        RT_LOG(RT_TAG_RIIVOLUTION) << "rejected overlay root (" << (source ? source : "unknown")
                  << "): " << PathToUtf8(root) << " is not a reachable directory" << std::endl;
        return;
    }

    fs::path normalized = fs::weakly_canonical(root, ec);
    if (ec) {
        normalized = root.lexically_normal();
    }

    const std::string comparable = RiivoComparablePath(normalized);
    const auto duplicate =
        std::find_if(overlays.begin(), overlays.end(), [&](const RuntimeRiivolution::Overlay& overlay) {
            return RiivoComparablePath(overlay.root) == comparable;
        });
    if (duplicate != overlays.end()) {
        return;
    }

    RT_LOG(RT_TAG_RIIVOLUTION) << "overlay root (" << (source ? source : "unknown")
              << "): " << PathToUtf8(normalized) << std::endl;
    overlays.push_back({std::move(normalized), std::nullopt});
}

std::vector<RuntimeRiivolution::Overlay> RiivoDiscoverRoots() {
    std::vector<RuntimeRiivolution::Overlay> overlays;

    // Discovery order is precedence order: DVDInit applies the roots in
    // reverse, so an explicitly configured root (command line first, then
    // Config.toml) always outranks the mod manifest.
    for (const auto& root : RuntimeConfigFile::OverlayRoots()) {
        // A relative overlay root resolves against the config file that named
        // it, never against whatever working directory the process happened
        // to be started in.
        RiivoAddRoot(overlays, RuntimeNandPath::ResolveConfiguredPath(root),
                     "command line or Config.toml");
    }

    // The one canonical Retro Rewind installation setup recorded. Only the
    // Retro Rewind product applies it: overlaying the base product with the
    // pack's menu archives made "base game" boot as a half-Retro-Rewind build.
    if (const auto retroRewindRoot =
            RuntimeProduct::IsRetroRewind() ? RuntimeConfigFile::RetroRewindRoot() : std::string{};
        !retroRewindRoot.empty()) {
        RiivoAddRoot(overlays, RuntimeNandPath::ResolveConfiguredPath(retroRewindRoot),
                     "canonical Retro Rewind installation");
    }

    for (const auto& root : RecompMod::DvdOverlayRoots()) {
        RiivoAddRoot(overlays, root, "recomp mod manifest");
    }

    return overlays;
}

// The Riivolution XMLs describing an overlay root, plus the SD-root directory
// that absolute external paths resolve against.
struct RiivoXmlSet {
    fs::path sdRoot;
    std::vector<fs::path> xmlFiles;
};

std::optional<RiivoXmlSet> RiivoFindXmls(const fs::path& overlayRoot) {
    std::error_code ec;

    // Distribution-pinned XML from recomp.yml: a path relative to the pack
    // folder. The pack folder sits inside the virtual SD root (e.g.
    // <sd>/RetroRewind6), so externals resolve against the root's parent.
    const std::string& configured = RecompMod::RiivolutionXml();
    if (!configured.empty()) {
        const fs::path configuredXml = overlayRoot / PathFromUtf8(configured);
        if (fs::is_regular_file(configuredXml, ec)) {
            return RiivoXmlSet{overlayRoot.parent_path(), {configuredXml}};
        }
    }

    // Dolphin-style discovery: the overlay root is itself a virtual SD root
    // carrying <root>/riivolution/*.xml.
    const fs::path xmlDirectory = overlayRoot / "riivolution";
    if (fs::is_directory(xmlDirectory, ec)) {
        std::vector<fs::path> xmlFiles;
        for (const auto& entry : fs::directory_iterator(xmlDirectory, ec)) {
            if (ec) {
                break;
            }
            if (entry.is_regular_file(ec) && entry.path().extension() == ".xml") {
                xmlFiles.push_back(entry.path());
            }
        }
        if (!xmlFiles.empty()) {
            // Sort so the same folder always produces the same disc.
            std::sort(xmlFiles.begin(), xmlFiles.end());
            return RiivoXmlSet{overlayRoot, std::move(xmlFiles)};
        }
    }

    return std::nullopt;
}

std::vector<RiivolutionContract::OptionSelection> RiivoManifestSelections() {
    std::vector<RiivolutionContract::OptionSelection> selections;
    for (const auto& selection : RecompMod::RiivolutionOptionSelections()) {
        selections.push_back({selection.section, selection.option, selection.choice});
    }
    return selections;
}

void RiivoCollectMappings(const RiivolutionContract::Patch& patch, const std::string& sdRootGeneric,
                          const std::string& xmlDirGeneric, RuntimeRiivolution::PatchSet& set) {
    const std::string patchRoot =
        RiivolutionContract::ResolvePatchRoot(sdRootGeneric, xmlDirGeneric, patch.root);
    std::error_code ec;

    // Dolphin applies each patch's file patches first, then its folder
    // patches; with last-registration-wins that means folders shadow files
    // within one patch, and later patches shadow earlier ones.
    for (const auto& file : patch.filePatches) {
        if (file.disc.empty()) {
            ++set.skippedExternals;
            continue;
        }
        // A disc path without a leading '/' names a file anywhere on the disc (Dolphin
        // FindFilenameNodeInFST), except "main.dol", the executable: replacement code never runs.
        const bool byName = file.disc[0] != '/';
        if (byName) {
            std::string lower = file.disc;
            RuntimeHle::LowerInPlace(lower);
            if (lower == "main.dol") {
                RT_LOG(RT_TAG_RIIVOLUTION) << "skipping a patch to main.dol: replacement game code is not supported"
                                           << std::endl;
                NoteSkippedCodePartImpl();
                continue;
            }
        }
        const auto resolved =
            RiivolutionContract::MakeAbsoluteFromRelative(sdRootGeneric, patchRoot, file.external);
        if (!resolved) {
            ++set.skippedExternals;
            continue;
        }
        const fs::path hostFile = PathFromUtf8(*resolved);
        if (!fs::is_regular_file(hostFile, ec)) {
            ++set.skippedExternals;
            continue;
        }
        RuntimeRiivolution::Mapping mapping{byName ? RuntimeRiivolution::Mapping::Kind::FileByName
                                                   : RuntimeRiivolution::Mapping::Kind::File,
                                            file.disc, hostFile, true, file.create};
        // Riivolution ignores the offset's low two bits (Dolphin: "seem to be ignored by actual
        // Riivolution").
        mapping.offset = file.offset & ~3u;
        mapping.fileOffset = file.fileoffset;
        mapping.length = file.length;
        mapping.resize = file.resize;
        set.mappings.push_back(std::move(mapping));
    }

    for (const auto& memory : patch.memoryPatches) {
        RuntimeRiivolution::MemoryWrite write;
        write.address = memory.offset | 0x80000000u;
        write.search = memory.search;
        write.align = memory.align;
        write.ocarina = memory.ocarina;
        const auto original = RiivolutionContract::Detail::ParseHexBytes(memory.original);
        if (!original) {
            RT_LOG(RT_TAG_RIIVOLUTION) << "WARNING: memory patch at 0x" << std::hex << write.address << std::dec
                                       << " has an unreadable original=\"" << memory.original << "\"; skipped"
                                       << std::endl;
            continue;
        }
        write.original = *original;
        if (!memory.valuefile.empty()) {
            const auto resolved =
                RiivolutionContract::MakeAbsoluteFromRelative(sdRootGeneric, patchRoot, memory.valuefile);
            const auto contents = resolved ? RiivoReadFile(PathFromUtf8(*resolved)) : std::nullopt;
            if (!contents) {
                ++set.skippedExternals;
                continue;
            }
            write.value.assign(contents->begin(), contents->end());
        } else {
            const auto value = RiivolutionContract::Detail::ParseHexBytes(memory.value);
            if (!value) {
                RT_LOG(RT_TAG_RIIVOLUTION) << "WARNING: memory patch at 0x" << std::hex << write.address << std::dec
                                           << " has an unreadable value=\"" << memory.value << "\"; skipped"
                                           << std::endl;
                continue;
            }
            write.value = *value;
        }
        set.memoryWrites.push_back(std::move(write));
    }

    for (const auto& folder : patch.folderPatches) {
        const auto resolved =
            RiivolutionContract::MakeAbsoluteFromRelative(sdRootGeneric, patchRoot, folder.external);
        if (!resolved) {
            ++set.skippedExternals;
            continue;
        }
        const fs::path hostFolder = PathFromUtf8(*resolved);
        if (!fs::is_directory(hostFolder, ec)) {
            ++set.skippedExternals;
            continue;
        }
        const auto kind = folder.disc.empty() ? RuntimeRiivolution::Mapping::Kind::FolderByName
                                              : RuntimeRiivolution::Mapping::Kind::Folder;
        set.mappings.push_back({kind, folder.disc, hostFolder, folder.recursive, folder.create});
    }
}

std::optional<RuntimeRiivolution::PatchSet> RiivoLoadPatchSet(const fs::path& overlayRoot,
                                                              RiivoState& state, std::string& displayName) {
    const auto xmlSet = RiivoFindXmls(overlayRoot);
    if (!xmlSet) {
        return std::nullopt;
    }

    const std::string gameId = RiivoGameId();
    const std::string sdRootGeneric = RiivoGenericText(xmlSet->sdRoot);
    const auto manifestSelections = RiivoManifestSelections();

    // Dolphin-compatible remembered choices; a recomp.yml pin overrides them.
    std::optional<RiivolutionContract::Config> config;
    const fs::path configXml =
        xmlSet->sdRoot / "riivolution" / "config" / (gameId.substr(0, 4) + ".xml");
    if (const auto configText = RiivoReadFile(configXml)) {
        config = RiivolutionContract::ParseConfigString(*configText);
    }

    RuntimeRiivolution::PatchSet set;
    for (const fs::path& xmlFile : xmlSet->xmlFiles) {
        const auto text = RiivoReadFile(xmlFile);
        if (!text) {
            RT_LOG(RT_TAG_RIIVOLUTION) << "WARNING: cannot read " << PathToUtf8(xmlFile)
                      << std::endl;
            continue;
        }

        auto disc = RiivolutionContract::ParseString(*text);
        if (!disc) {
            RT_LOG(RT_TAG_RIIVOLUTION) << "WARNING: " << PathToUtf8(xmlFile)
                      << " is not a valid Riivolution XML (version 1 wiidisc); ignoring it"
                      << std::endl;
            continue;
        }
        if (!disc->IsValidForGame(gameId, std::nullopt, std::nullopt)) {
            RT_LOG(RT_TAG_RIIVOLUTION) << PathToUtf8(xmlFile) << ": not valid for " << gameId
                      << ", skipped" << std::endl;
            continue;
        }

        if (displayName.empty() && !disc->sections.empty() && !disc->sections.front().name.empty()) {
            displayName = disc->sections.front().name;
        }
        if (config) {
            RiivolutionContract::ApplyConfigDefaults(*disc, *config);
        }
        RiivolutionContract::ApplySelections(*disc, manifestSelections);

        const auto activePatches = disc->GeneratePatches(gameId);
        const std::string xmlDirGeneric = RiivoGenericText(xmlFile.parent_path());

        const size_t before = set.mappings.size();
        for (const auto& patch : activePatches) {
            RiivoCollectMappings(patch, sdRootGeneric, xmlDirGeneric, set);
        }

        // Highest-priority overlay with a <savegame> wins.
        if (!state.saveRedirect) {
            if (const auto* savegame = RiivolutionContract::FindSavegamePatch(activePatches)) {
                if (const auto resolvedSave = RiivolutionContract::MakeAbsoluteFromRelative(
                        sdRootGeneric, xmlDirGeneric, savegame->external)) {
                    state.saveRedirect =
                        RuntimeRiivolution::SaveRedirect{PathFromUtf8(*resolvedSave),
                                                         savegame->clone};
                    RT_LOG(RT_TAG_RIIVOLUTION) << "savegame redirect: "
                              << PathToUtf8(state.saveRedirect->hostDirectory)
                              << (savegame->clone ? " (clone)" : "") << std::endl;
                }
            }
        }

        // A pack whose XML parses but activates nothing is the most confusing
        // failure this layer has: the game boots, plays, and quietly shows
        // vanilla content. Always say what happened.
        RT_LOG(RT_TAG_RIIVOLUTION) << PathToUtf8(xmlFile) << ": " << activePatches.size()
                  << " active patch(es), " << (set.mappings.size() - before) << " mapping(s)"
                  << std::endl;
        if (activePatches.empty()) {
            RT_LOG(RT_TAG_RIIVOLUTION) << "WARNING: " << PathToUtf8(xmlFile)
                      << " has no enabled options for " << gameId
                      << "; check the riivolution option selections (recomp.yml) or "
                      << sdRootGeneric << "/riivolution/config/" << gameId.substr(0, 4) << ".xml"
                      << std::endl;
        }
    }

    if (set.skippedExternals != 0) {
        RT_LOG(RT_TAG_RIIVOLUTION) << PathToUtf8(overlayRoot) << ": skipped "
                  << set.skippedExternals << " mapping(s) whose external path does not exist"
                  << std::endl;
    }

    return set;
}

void RiivoInitialize() {
    g_riivoState.overlays = RiivoDiscoverRoots();
    for (auto& overlay : g_riivoState.overlays) {
        overlay.patches = RiivoLoadPatchSet(overlay.root, g_riivoState, overlay.displayName);
        if (overlay.displayName.empty()) {
            overlay.displayName = PathToUtf8(overlay.root.filename());
        }
    }
}

} // namespace

namespace RuntimeRiivolution {

const std::vector<Overlay>& Overlays() {
    std::call_once(g_riivoOnce, RiivoInitialize);
    return g_riivoState.overlays;
}

const std::optional<SaveRedirect>& GetSaveRedirect() {
    std::call_once(g_riivoOnce, RiivoInitialize);
    return g_riivoState.saveRedirect;
}

namespace {

struct GuestRange {
    uint32_t start = 0;
    uint32_t end = 0;  // exclusive
    bool Contains(uint32_t a) const { return a >= start && a < end; }
};

struct DolLayout {
    std::vector<GuestRange> code;  // text sections
    std::vector<GuestRange> data;  // data sections, BSS, low memory
    uint32_t imageEnd = 0;         // end of the highest section, for search patches
};

uint32_t ReadBe32(const std::string& bytes, size_t at) {
    return (uint32_t(uint8_t(bytes[at])) << 24) | (uint32_t(uint8_t(bytes[at + 1])) << 16) |
           (uint32_t(uint8_t(bytes[at + 2])) << 8) | uint32_t(uint8_t(bytes[at + 3]));
}

// The DOL header: 7 text then 11 data sections (load address at 0x48, size at 0x90), then BSS.
std::optional<DolLayout> ReadDolLayout() {
    const fs::path dol = RuntimeDvd::HostPathFor("/sys/main.dol");
    const auto bytes = dol.empty() ? std::nullopt : RiivoReadFile(dol);
    if (!bytes || bytes->size() < 0x100) {
        return std::nullopt;
    }
    DolLayout layout;
    layout.data.push_back({0x80000000u, 0x80004000u});  // low memory (OS globals, below the DOL) // nsmbw-va: not an address
    for (int i = 0; i < 18; ++i) {
        const uint32_t address = ReadBe32(*bytes, 0x48 + size_t(i) * 4);
        const uint32_t size = ReadBe32(*bytes, 0x90 + size_t(i) * 4);
        if (address == 0 || size == 0) {
            continue;
        }
        (i < 7 ? layout.code : layout.data).push_back({address, address + size});
        layout.imageEnd = std::max(layout.imageEnd, address + size);
    }
    const uint32_t bss = ReadBe32(*bytes, 0xD8), bssSize = ReadBe32(*bytes, 0xDC);
    if (bss != 0 && bssSize != 0) {
        layout.data.push_back({bss, bss + bssSize});
        layout.imageEnd = std::max(layout.imageEnd, bss + bssSize);
    }
    return layout;
}

enum class Target { Data, Code, Outside };

Target Classify(const DolLayout& layout, uint32_t address, size_t length) {
    bool allData = true;
    for (size_t i = 0; i < length; ++i) {
        const uint32_t a = address + uint32_t(i);
        for (const GuestRange& r : layout.code) {
            if (r.Contains(a)) return Target::Code;
        }
        bool inData = false;
        for (const GuestRange& r : layout.data) {
            inData = inData || r.Contains(a);
        }
        allData = allData && inData;
    }
    return allData ? Target::Data : Target::Outside;
}

bool MatchesAt(uint32_t address, const std::vector<uint8_t>& bytes) {
    if (!Memory::Contains(address, uint32_t(bytes.size()))) return false;
    for (size_t i = 0; i < bytes.size(); ++i) {
        if (Memory::Read8(address + uint32_t(i)) != bytes[i]) return false;
    }
    return true;
}

}  // namespace

size_t ApplyMemoryPatches() {
    std::call_once(g_riivoOnce, RiivoInitialize);
    size_t total = 0, applied = 0, code = 0, outside = 0, mismatched = 0;
    for (const auto& overlay : g_riivoState.overlays) {
        if (overlay.patches) total += overlay.patches->memoryWrites.size();
    }
    if (total == 0) {
        return 0;
    }
    const auto layout = ReadDolLayout();
    if (!layout) {
        RT_LOG(RT_TAG_RIIVOLUTION) << "WARNING: /sys/main.dol's header could not be read; " << total
                                   << " memory patch(es) not applied" << std::endl;
        return 0;
    }
    // Lowest priority first, so a higher mod's write to the same bytes wins (as for files).
    for (auto overlay = g_riivoState.overlays.rbegin(); overlay != g_riivoState.overlays.rend(); ++overlay) {
        if (!overlay->patches) continue;
        for (const MemoryWrite& write : overlay->patches->memoryWrites) {
            if (write.ocarina) {
                ++code;
                RT_LOG(RT_TAG_RIIVOLUTION) << overlay->displayName
                                           << ": ocarina code hook not supported, skipped" << std::endl;
                continue;
            }
            if (write.value.empty()) continue;
            uint32_t address = write.address;
            if (write.search) {
                // Dolphin searches all of RAM; at this point (before the game runs) that is the DOL
                // image and low memory, which is what is searched here: the RELs this runtime has
                // already placed in RAM would not be there yet on a Wii.
                if (write.original.empty() || write.align == 0) continue;
                const uint32_t length = layout->imageEnd - 0x80000000u;
                bool found = false;
                for (uint32_t i = 0; i + write.original.size() <= length; i += write.align) {
                    if (MatchesAt(0x80000000u + i, write.original)) {
                        address = 0x80000000u + i;
                        found = true;
                        break;
                    }
                }
                if (!found) {
                    ++mismatched;
                    RT_LOG(RT_TAG_RIIVOLUTION) << overlay->displayName
                                               << ": search memory patch found no match; skipped" << std::endl;
                    continue;
                }
            } else {
                if (write.address == 0x80000000u) continue;  // offset 0: Dolphin ignores it
                if (!write.original.empty() && !MatchesAt(address, write.original)) {
                    ++mismatched;
                    RT_LOG(RT_TAG_RIIVOLUTION) << overlay->displayName << ": memory patch at 0x" << std::hex
                                               << address << std::dec
                                               << " skipped, the bytes there are not its original" << std::endl;
                    continue;
                }
            }
            switch (Classify(*layout, address, write.value.size())) {
            case Target::Code:
                ++code;
                RT_LOG(RT_TAG_RIIVOLUTION) << overlay->displayName << ": memory patch at 0x" << std::hex << address
                                           << std::dec << " changes game code; not supported, skipped" << std::endl;
                continue;
            case Target::Outside:
                ++outside;
                RT_LOG(RT_TAG_RIIVOLUTION) << overlay->displayName << ": memory patch at 0x" << std::hex << address
                                           << std::dec << " is outside the game's data; skipped" << std::endl;
                continue;
            case Target::Data:
                break;
            }
            for (size_t i = 0; i < write.value.size(); ++i) {
                Memory::Write8(address + uint32_t(i), write.value[i]);
            }
            ++applied;
            RT_LOG(RT_TAG_RIIVOLUTION) << overlay->displayName << ": memory patch at 0x" << std::hex << address
                                       << std::dec << " applied (" << write.value.size() << " bytes)" << std::endl;
        }
    }
    g_skippedCodeParts.fetch_add(code, std::memory_order_relaxed);
    RT_LOG(RT_TAG_RIIVOLUTION) << "memory patches: " << applied << " applied, " << code << " to code (skipped), "
                               << outside << " outside the game's data (skipped), " << mismatched
                               << " not matching (skipped), of " << total << std::endl;
    return applied;
}

std::vector<std::string> ActiveModNames() {
    std::call_once(g_riivoOnce, RiivoInitialize);
    std::vector<std::string> names;
    for (const auto& overlay : g_riivoState.overlays) {
        names.push_back(overlay.displayName);
    }
    return names;
}

size_t SkippedCodeParts() { return g_skippedCodeParts.load(std::memory_order_relaxed); }
void NoteSkippedCodePart() { NoteSkippedCodePartImpl(); }

} // namespace RuntimeRiivolution
