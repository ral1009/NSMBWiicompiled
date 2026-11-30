#pragma once

#include <filesystem>
#include <string>

// Disc files a product generates at startup, served in place of the disc's own (NSMBW: the pause
// menu layout with an Options button, nsmbw_layout_patch.cpp). The hook runs once inside DVDInit,
// after the disc and any overlay roots are indexed and before the FST is published, so a
// replacement may have a different size: the guest allocates its buffer from the published FST.
namespace RuntimeDvd {
using GeneratedFilesHook = void (*)();
void SetGeneratedFilesHook(GeneratedFilesHook hook) noexcept;

// Inside the hook: the host file currently served for a disc path ("/Layout/a/a.arc"), or an
// empty path when there is none.
std::filesystem::path HostPathFor(const std::string& dvdPath);
// Inside the hook: true when a Riivolution/overlay root supplies `dvdPath` (its host file is not
// the extracted disc's own). Lets a generator leave a mod's file alone.
bool IsReplacedByMod(const std::string& dvdPath);
// Inside the hook: serve `hostPath` for `dvdPath` from now on. False when it can't be read.
bool ServeFile(const std::string& dvdPath, const std::filesystem::path& hostPath);

// After DVDInit: serve another host file of exactly the same size for a published path (NSMBW's
// title-screen biomes, nsmbw_title_biome.cpp). Reads look the host path up each time, so the next
// read uses it. Call it only while nothing is reading that file: the path is swapped unlocked.
// False when the path is unknown or the size differs.
bool RetargetFile(const std::string& dvdPath, const std::filesystem::path& hostPath);
} // namespace RuntimeDvd
