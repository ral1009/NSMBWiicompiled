#pragma once

#include <filesystem>
#include <string>

namespace nsmbw_menu_art {
// Japanese discs put their fonts directly under JP/Font; EU and US discs
// use a language-specific subfolder. Keep the existing western fallback order.
inline std::filesystem::path FindFontDirectory(const std::filesystem::path& files,
                                                const char* prefix, bool japanese, bool korean = false, bool taiwanese = false) {
    // K has its own font directory. Never borrow another region for Korean.
    if (taiwanese) return files / "TW" / "Font";
    if (korean) return files / "KR" / "Font";
    namespace fs = std::filesystem;
    std::error_code ec;
    const auto jp = files / "JP" / "Font";
    const auto exists = [&](const fs::path& path) { return fs::is_directory(path, ec); };
    if (japanese && exists(jp)) return jp;
    for (const char* region : {"EU", "US"}) {
        const auto own = files / region / (std::string(prefix) + region) / "Font";
        if (exists(own)) return own;
    }
    for (const char* region : {"EU", "US"}) {
        const auto english = files / region / (std::string("Eng") + region) / "Font";
        if (exists(english)) return english;
    }
    for (const char* region : {"EU", "US"}) {
        for (const auto& entry : fs::directory_iterator(files / region, ec)) {
            if (exists(entry.path() / "Font")) return entry.path() / "Font";
        }
    }
    if (exists(jp)) return jp;
    return japanese ? jp : files / "EU" / "EngEU" / "Font";
}
} // namespace nsmbw_menu_art
