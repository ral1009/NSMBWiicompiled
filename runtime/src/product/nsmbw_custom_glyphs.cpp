// Loads the player's button-icon packs from <user data>\glyphs\. Each sub-folder is a pack:
//   <control>.png   one icon per control, named like projects/nsmbw/assets/button_glyphs/<set>/
//                   ("south.png", "left_shoulder.png", "dpad.png"; keyboard: "space.png", "a.png")
//   glyphs.ini      optional:  name = <menu label>      (default: the folder name)
//                              base = xbox | playstation | switch | keyboard   (default: xbox)
//                              for  = <SDL pad types, comma-separated>, and/or keyboard
//                              for_name = <text in the pad's SDL name, comma-separated>
//
// A folder with Dolphin texture files (tex1_<w>x<h>_<hash>_<format>.png, at any depth) works too
// (GitHub issue 18): those replace the game's icon textures as they are, so the pictures stay the
// same whatever the player's bindings.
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
// A Dolphin file can be a whole icon sheet drawn at 8x or more.
constexpr uintmax_t kMaxTextureBytes = 16u << 20;
constexpr uint32_t kMaxTextureSide = 4096;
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

// Reads a file that must be a PNG of at most maxSide pixels; logs why when it can't be used.
bool ReadPng(const fs::path& path, const std::string& label, uintmax_t maxBytes, uint32_t maxSide,
             std::vector<uint8_t>& png) {
    std::error_code ec;
    const uintmax_t size = fs::file_size(path, ec);
    if (ec || size == 0 || size > maxBytes) {
        std::fprintf(stderr, "[glyphs] %s skipped: %s\n", label.c_str(),
                     ec ? "unreadable" : size == 0 ? "empty" : "the file is too large");
        return false;
    }
    png.resize(static_cast<size_t>(size));
    std::ifstream in(path, std::ios::binary);
    if (!in.read(reinterpret_cast<char*>(png.data()), static_cast<std::streamsize>(png.size()))) {
        std::fprintf(stderr, "[glyphs] %s skipped: unreadable\n", label.c_str());
        return false;
    }
    uint32_t width = 0, height = 0;
    if (!PngSize(png, width, height)) {
        std::fprintf(stderr, "[glyphs] %s skipped: not a PNG file\n", label.c_str());
        return false;
    }
    if (width == 0 || height == 0 || width > maxSide || height > maxSide) {
        std::fprintf(stderr, "[glyphs] %s skipped: %ux%u (at most %ux%u)\n", label.c_str(), width, height, maxSide, maxSide);
        return false;
    }
    return true;
}

// tex1_<width>x<height>_<hash>_<format>. Names with more parts (mipmaps, a palette hash) are not
// button icons and are left out.
bool ParseTextureName(const std::string& stem, Texture& texture) {
    unsigned width = 0, height = 0, format = 0;
    unsigned long long hash = 0;
    int end = 0;
    if (std::sscanf(stem.c_str(), "tex1_%ux%u_%16llx_%u%n", &width, &height, &hash, &format, &end) != 4 ||
        static_cast<size_t>(end) != stem.size() || width == 0 || height == 0 || width > 1024 || height > 1024) {
        return false;
    }
    texture.hash = hash;
    texture.width = static_cast<uint16_t>(width);
    texture.height = static_cast<uint16_t>(height);
    texture.format = format;
    return true;
}

// Dolphin packs keep their files several folders deep (<ID>\Load\Textures\<ID>\), so the whole
// pack folder is searched. The file count is capped in case someone drops a full HD pack here.
void LoadTextures(const fs::path& dir, Pack& pack) {
    constexpr size_t kMaxTextures = 256;
    std::error_code ec;
    std::vector<fs::path> files;
    for (fs::recursive_directory_iterator it(dir, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end;
         it.increment(ec)) {
        std::error_code fileEc;
        const std::string name = Lower(it->path().filename().string());
        if (name.rfind("tex1_", 0) == 0 && name.ends_with(".png") && it->is_regular_file(fileEc)) files.push_back(it->path());
    }
    if (files.size() > kMaxTextures) {
        std::fprintf(stderr, "[glyphs] %s: %zu textures is not a button-icon pack; install it as an HD texture pack\n",
                     pack.folder.c_str(), files.size());
        return;
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& path : files) {
        const std::string label = pack.folder + "/" + path.filename().string();
        Texture texture;
        if (!ParseTextureName(Lower(path.stem().string()), texture)) {
            std::fprintf(stderr, "[glyphs] %s skipped: not a tex1_<width>x<height>_<hash>_<format> name\n", label.c_str());
            continue;
        }
        if (ReadPng(path, label, kMaxTextureBytes, kMaxTextureSide, texture.png)) pack.textures.push_back(std::move(texture));
    }
}

bool LoadPack(const fs::path& dir, Pack& pack) {
    pack.folder = dir.filename().string();
    pack.name = pack.folder;
    ReadIni(dir / "glyphs.ini", pack);
    std::error_code ec;
    std::vector<fs::path> files;
    for (const auto& entry : fs::directory_iterator(dir, ec)) {
        const std::string name = Lower(entry.path().filename().string());
        if (entry.is_regular_file(ec) && name.ends_with(".png") && name.rfind("tex1_", 0) != 0) files.push_back(entry.path());
    }
    std::sort(files.begin(), files.end());
    for (const fs::path& path : files) {
        File file;
        file.control = Lower(path.stem().string());
        if (ReadPng(path, pack.folder + "/" + path.filename().string(), kMaxFileBytes, kMaxSide, file.png)) {
            pack.files.push_back(std::move(file));
        }
    }
    LoadTextures(dir, pack);
    return !pack.files.empty() || !pack.textures.empty();
}

std::vector<Pack> LoadAll() {
    std::vector<Pack> packs;
    const fs::path root = RuntimeConfigFile::ApplicationDataDirectory() / "glyphs";
    std::error_code ec;
    // Created empty so the player can find where packs go.
    fs::create_directories(root, ec);
    std::vector<fs::path> dirs;
    for (const auto& entry : fs::directory_iterator(root, ec)) {
        if (entry.is_directory(ec)) {
            dirs.push_back(entry.path());
        } else if (Lower(entry.path().extension().string()) == ".png") {
            std::fprintf(stderr, "[glyphs] %s is not in a folder: put a pack's files in glyphs\\<pack name>\\\n",
                         entry.path().filename().string().c_str());
        }
    }
    std::sort(dirs.begin(), dirs.end());
    for (const fs::path& dir : dirs) {
        Pack pack;
        if (!LoadPack(dir, pack)) {
            std::fprintf(stderr, "[glyphs] %s: no usable .png files, not offered\n", pack.folder.c_str());
            continue;
        }
        std::fprintf(stderr, "[glyphs] pack '%s' (%s): %zu icons, %zu Dolphin textures, base %s\n", pack.name.c_str(),
                     pack.folder.c_str(), pack.files.size(), pack.textures.size(), pack.base.c_str());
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
