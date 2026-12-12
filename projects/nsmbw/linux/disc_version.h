#pragma once
#include "nsmbw_disc_revision.h"

#include <filesystem>
#include <stdexcept>
#include <string>

// The header has already been checked for eight readable bytes by the caller.
// Recognizing a revision does NOT claim gameplay support: CheckLinuxDisc still
// requires its exact native library, with no fallback to a different revision.
inline std::string NsmbwLinuxDiscVersion(const char (&header)[8]) {
    if (const auto* version = FindNsmbwDiscRevision(header)) return std::string(version->tag);
    const std::string id(header, 6);
    const unsigned rev = static_cast<unsigned char>(header[7]);
    throw std::runtime_error("Unsupported disc: " + id + " revision " + std::to_string(rev) +
                             ". Use NSMB Wii PAL revision 1 or 2, USA revision 1 or 2, Japan revision 1 or 2, Korea revision 0, or Asia/Taiwan revision 0 (private research library required).");
}

inline const char* NsmbwLinuxDiscLabel(const std::string& version) {
    for (const auto& supported : kNsmbwDiscRevisions) {
        if (supported.tag == version) return supported.label;
    }
    return "Unknown game version";
}

// Keep the original CPU selection policy, but never select a different region/revision.
inline std::filesystem::path NsmbwLinuxGameLibrary(const std::filesystem::path& dir,
                                                    const std::string& version, bool fastCpu) {
    namespace fs = std::filesystem;
    const auto stem = dir / ("NSMBWCompiled-" + version);
    const fs::path fast = stem.string() + ".so";
    const fs::path compat = stem.string() + "-compat.so";
    if (fastCpu && fs::is_regular_file(fast)) return fast;
    if (fs::is_regular_file(compat)) return compat;
    if (fs::is_regular_file(fast)) throw std::runtime_error("This CPU needs the compat game library: " + compat.filename().string());
    throw std::runtime_error("Game library missing for this disc: " + fast.filename().string());
}
