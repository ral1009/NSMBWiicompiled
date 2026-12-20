// Loads the player's button-icon packs from <user data>\glyphs\. Each sub-folder is a pack:
//   <control>.png   one icon per control, named like projects/nsmbw/assets/button_glyphs/<set>/
//                   ("south.png", "left_shoulder.png", "dpad.png"; keyboard: "space.png", "a.png")
//   glyphs.ini      optional:  name = <menu label>      (default: the folder name)
//                              base = xbox | playstation | switch | keyboard   (default: xbox)
//                              for  = <SDL pad types, comma-separated>, and/or keyboard
//                              for_name = <text in the pad's SDL name, comma-separated>
//
// Packs are read once, at the first use, and their PNG bytes are never freed: aurora's patch-image
// cache (texture_replacement.cpp s_patchImages) and the ImGui texture cache in
// nsmbw_button_glyphs key decoded images by buffer address, so a freed buffer whose address was
// reused by a new file would show the old picture. That is also why there is no reload.
//
// A file that is not a PNG, is larger than 1 MiB, or is wider or taller than 1024 pixels is skipped
// with a log line: handed to aurora, an image that fails to decode clears its cell, and the game's
// own icon would vanish instead of falling back to the pack's base set.

#include "nsmbw_custom_glyphs.h"

#include "runtime_config.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string_view>

namespace nsmbw_custom_glyphs {
namespace {
namespace fs = std::filesystem;

constexpr uintmax_t kMaxFileBytes = 1u << 20;
constexpr uint32_t kMaxSide = 1024;
constexpr const char* kBases[] = {"xbox", "playstation", "switch", "keyboard"};

std::string Lower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string Trim(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return std::string(s.substr(first, last - first + 1));
}

std::vector<std::string> SplitList(const std::string& value) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= value.size()) {
        const size_t comma = value.find(',', start);
        std::string item = Trim(std::string_view(value).substr(start, comma == std::string::npos ? std::string::npos : comma - start));
        if (!item.empty()) out.push_back(std::move(item));
        if (comma == std::string::npos) break;
        start = comma + 1;
    }
    return out;
}

// PNG signature, then the IHDR chunk, which the format requires to come first: width and height
// are big-endian words at bytes 16 and 20. Checks the header only; aurora decodes the rest.
bool PngSize(const std::vector<uint8_t>& data, uint32_t& width, uint32_t& height) {
    static constexpr uint8_t kSignature[8] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};
    if (data.size() < 24 || !std::equal(std::begin(kSignature), std::end(kSignature), data.begin())) return false;
    if (std::string_view(reinterpret_cast<const char*>(data.data()) + 12, 4) != "IHDR") return false;
    const auto word = [&](size_t at) {
        return uint32_t(data[at]) << 24 | uint32_t(data[at + 1]) << 16 | uint32_t(data[at + 2]) << 8 | data[at + 3];
    };
    width = word(16);
    height = word(20);
    return true;
}

void ReadIni(const fs::path& path, Pack& pack) {
    std::ifstream in(path);
    if (!in) return;
    std::string line;
    int number = 0;
    while (std::getline(in, line)) {
        ++number;
        if (const auto comment = line.find_first_of(";#"); comment != std::string::npos) line.resize(comment);
        const std::string text = Trim(line);
        if (text.empty()) continue;
        const auto eq = text.find('=');
        if (eq == std::string::npos) {
            std::fprintf(stderr, "[glyphs] %s line %d: no '=', ignored\n", pack.folder.c_str(), number);
            continue;
        }
        const std::string key = Lower(Trim(std::string_view(text).substr(0, eq)));
        const std::string value = Trim(std::string_view(text).substr(eq + 1));
        if (key == "name") {
            if (!value.empty()) pack.name = value;
        } else if (key == "base") {
            const std::string base = Lower(value);
            if (std::find_if(std::begin(kBases), std::end(kBases), [&](const char* b) { return base == b; }) != std::end(kBases)) {
                pack.base = base;
            } else {
                std::fprintf(stderr, "[glyphs] %s: base '%s' is not xbox, playstation, switch or keyboard; using xbox\n",
                             pack.folder.c_str(), value.c_str());
            }
        } else if (key == "for") {
            for (const std::string& item : SplitList(value)) {
                const std::string type = Lower(item);
                if (type == "keyboard") {
                    pack.forKeyboard = true;
                    continue;
                }
                const SDL_GamepadType parsed = SDL_GetGamepadTypeFromString(type.c_str());
                if (parsed != SDL_GAMEPAD_TYPE_UNKNOWN) {
                    pack.forTypes.push_back(parsed);
                    continue;
                }
                std::string known = "keyboard";
                for (int t = SDL_GAMEPAD_TYPE_STANDARD; t < SDL_GAMEPAD_TYPE_COUNT; ++t) {
                    if (const char* name = SDL_GetGamepadStringForType(static_cast<SDL_GamepadType>(t))) {
                        known += ", ";
                        known += name;
                    }
                }
                std::fprintf(stderr, "[glyphs] %s: unknown pad type '%s' in for (known: %s)\n", pack.folder.c_str(),
                             item.c_str(), known.c_str());
            }
        } else if (key == "for_name") {
            for (const std::string& item : SplitList(value)) pack.forNames.push_back(Lower(item));
        } else {
            std::fprintf(stderr, "[glyphs] %s: unknown setting '%s', ignored\n", pack.folder.c_str(), key.c_str());
        }
    }
}

bool LoadPack(const fs::path& dir, Pack& pack) {
    pack.folder = dir.filename().string();
    pack.name = pack.folder;
    ReadIni(dir / "glyphs.ini", pack);
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        if (entry.is_regular_file(ec) && Lower(entry.path().extension().string()) == ".png") files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& path : files) {
        const std::string fileName = path.filename().string();
        const uintmax_t size = fs::file_size(path, ec);
        if (ec || size == 0 || size > kMaxFileBytes) {
            std::fprintf(stderr, "[glyphs] %s/%s skipped: %s\n", pack.folder.c_str(), fileName.c_str(),
                         ec ? "unreadable" : size == 0 ? "empty" : "larger than 1 MiB");
            continue;
        }
        File file;
        file.control = Lower(path.stem().string());
        file.png.resize(static_cast<size_t>(size));
        std::ifstream in(path, std::ios::binary);
        if (!in.read(reinterpret_cast<char*>(file.png.data()), static_cast<std::streamsize>(file.png.size()))) {
            std::fprintf(stderr, "[glyphs] %s/%s skipped: unreadable\n", pack.folder.c_str(), fileName.c_str());
            continue;
        }
        uint32_t width = 0, height = 0;
        if (!PngSize(file.png, width, height)) {
            std::fprintf(stderr, "[glyphs] %s/%s skipped: not a PNG file\n", pack.folder.c_str(), fileName.c_str());
            continue;
        }
        if (width == 0 || height == 0 || width > kMaxSide || height > kMaxSide) {
            std::fprintf(stderr, "[glyphs] %s/%s skipped: %ux%u (at most 1024x1024)\n", pack.folder.c_str(),
                         fileName.c_str(), width, height);
            continue;
        }
        pack.files.push_back(std::move(file));
    }
    return !pack.files.empty();
}

std::vector<Pack> LoadAll() {
    std::vector<Pack> packs;
    const fs::path root = RuntimeConfigFile::ApplicationDataDirectory() / "glyphs";
    std::error_code ec;
    // Created empty so the player can find where packs go.
    fs::create_directories(root, ec);
    std::vector<fs::path> dirs;
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (entry.is_directory(ec)) dirs.push_back(entry.path());
    }
    std::sort(dirs.begin(), dirs.end());
    for (const fs::path& dir : dirs) {
        Pack pack;
        if (!LoadPack(dir, pack)) {
            std::fprintf(stderr, "[glyphs] %s: no usable .png files, not offered\n", pack.folder.c_str());
            continue;
        }
        std::fprintf(stderr, "[glyphs] pack '%s' (%s): %zu icons, base %s\n", pack.name.c_str(), pack.folder.c_str(),
                     pack.files.size(), pack.base.c_str());
        packs.push_back(std::move(pack)); // moving a vector keeps its buffer, so the png addresses hold
    }
    return packs;
}

} // namespace

const std::vector<Pack>& Packs() {
    static const std::vector<Pack> packs = LoadAll();
    return packs;
}

} // namespace nsmbw_custom_glyphs
