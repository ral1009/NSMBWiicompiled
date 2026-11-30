// See nsmbw_mod_config.h. Moved out of the launcher's Mods window (2026-11-30) so the in-game Mods
// menu edits the same things the same way.
#include "nsmbw_mod_config.h"

#include "runtime_config.h"
#include "hle/riivolution_contract.h"

#include <algorithm>
#include <cwctype>
#include <fstream>
#include <map>
#include <optional>
#include <sstream>

namespace fs = std::filesystem;
namespace rc = RiivolutionContract;

namespace nsmbw_mod_config {
namespace {

std::optional<std::string> ReadText(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

std::vector<fs::path> XmlFiles(const fs::path& root) {
    std::vector<fs::path> files;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(root / "riivolution", ec)) {
        if (e.is_regular_file(ec) && e.path().extension() == ".xml") files.push_back(e.path());
    }
    std::sort(files.begin(), files.end());
    return files;
}

std::string XmlAttr(const std::string& s) {
    std::string out;
    for (const char ch : s) {
        switch (ch) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        default: out += ch;
        }
    }
    return out;
}

}  // namespace

// The setup window only lets the game start with a supported disc, so the fallback is only for a
// menu opened before a disc is set.
std::string GameId() {
    std::ifstream in(RuntimeConfigFile::ResolvedDvdRoot() / "sys" / "boot.bin", std::ios::binary);
    char id[6]{};
    if (in.read(id, sizeof(id))) return std::string(id, 6);
    return "SMNP01";
}

fs::path ModsDir() { return RuntimeConfigFile::ApplicationDataDirectory() / "mods"; }

fs::path ConfigXmlPath(const fs::path& root) {
    return root / "riivolution" / "config" / (GameId().substr(0, 4) + ".xml");
}

std::string Comparable(const fs::path& p) {
    std::error_code ec;
    fs::path c = fs::weakly_canonical(p, ec);
    if (ec) c = p.lexically_normal();
    std::wstring w = c.wstring();
    std::transform(w.begin(), w.end(), w.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
    return RuntimeConfigFile::PathToUtf8(fs::path(w));
}

bool HasRiivolutionXml(const fs::path& root) { return !XmlFiles(root).empty(); }

void Inspect(Mod& mod) {
    const std::string gameId = GameId();
    std::map<std::string, uint32_t> saved;
    if (const auto text = ReadText(ConfigXmlPath(mod.root))) {
        if (const auto config = rc::ParseConfigString(*text)) {
            for (const auto& o : config->options) saved[o.id] = o.defaultChoice;
        }
    }
    for (const fs::path& xml : XmlFiles(mod.root)) {
        const auto text = ReadText(xml);
        if (!text) continue;
        const auto disc = rc::ParseString(*text);
        if (!disc) continue;
        ++mod.xmlCount;
        if (!disc->IsValidForGame(gameId, std::nullopt, std::nullopt)) continue;
        mod.forThisGame = true;
        // Named after its first options section, which is what Riivolution's own menu shows; the
        // folder name ("riivolution-nsmbw-wario-waluigi") otherwise. riivolution.cpp uses the same rule.
        if (!mod.namedBySection && !disc->sections.empty() && !disc->sections.front().name.empty()) {
            mod.name = disc->sections.front().name;
            mod.namedBySection = true;
        }
        for (const auto& patch : disc->patches) mod.memoryPatches += patch.memoryPatches.size();
        for (const auto& section : disc->sections) {
            for (const auto& option : section.options) {
                ModOption o;
                o.id = option.id.empty() ? section.name + option.name : option.id;
                o.label = section.name + ": " + option.name;
                o.name = option.name;
                for (const auto& c : option.choices) o.choices.push_back(c.name);
                const auto it = saved.find(o.id);
                o.choice = it != saved.end() ? it->second : option.selectedChoice;
                if (o.choice > o.choices.size()) o.choice = 0;
                mod.options.push_back(std::move(o));
            }
        }
    }
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(mod.root, ec); !ec && it != fs::recursive_directory_iterator();
         it.increment(ec)) {
        if (!it->is_regular_file(ec)) continue;
        std::wstring name = it->path().filename().wstring();
        std::transform(name.begin(), name.end(), name.begin(), [](wchar_t ch) { return static_cast<wchar_t>(std::towlower(ch)); });
        const auto endsWith = [&](const wchar_t* s) {
            const std::wstring suffix(s);
            return name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
        };
        if (endsWith(L".rel") || endsWith(L".rel.lz") || endsWith(L".dol")) ++mod.codeFiles;  // disc RELs are .rel.LZ
    }
}

std::vector<Mod> LoadMods() {
    std::vector<Mod> mods;
    std::vector<std::string> seen;
    const std::string managedDir = Comparable(ModsDir());
    const auto isManaged = [&](const fs::path& root) {
        const std::string c = Comparable(root);
        return c.size() > managedDir.size() && c.compare(0, managedDir.size(), managedDir) == 0;
    };
    for (const std::string& value : RuntimeConfigFile::OverlayRoots()) {
        Mod mod;
        mod.configValue = value;
        mod.root = RuntimeConfigFile::ResolveRelativeToConfig(value);
        mod.name = RuntimeConfigFile::PathToUtf8(mod.root.filename());
        mod.enabled = true;
        mod.managed = isManaged(mod.root);
        std::error_code ec;
        mod.missing = !fs::is_directory(mod.root, ec);
        if (!mod.missing) Inspect(mod);
        seen.push_back(Comparable(mod.root));
        mods.push_back(std::move(mod));
    }
    std::vector<Mod> installed;
    std::error_code ec;
    for (const auto& e : fs::directory_iterator(ModsDir(), ec)) {
        if (!e.is_directory(ec)) continue;
        if (std::find(seen.begin(), seen.end(), Comparable(e.path())) != seen.end()) continue;
        Mod mod;
        mod.root = e.path();
        mod.configValue = "mods/" + RuntimeConfigFile::PathToUtf8(e.path().filename());
        mod.name = RuntimeConfigFile::PathToUtf8(e.path().filename());
        mod.managed = true;
        Inspect(mod);
        installed.push_back(std::move(mod));
    }
    std::sort(installed.begin(), installed.end(), [](const Mod& a, const Mod& b) { return a.name < b.name; });
    for (auto& m : installed) mods.push_back(std::move(m));
    return mods;
}

bool SaveEnabled(const std::vector<Mod>& mods) {
    std::vector<std::string> roots;
    for (const Mod& m : mods) {
        if (m.enabled) roots.push_back(m.configValue);
    }
    return RuntimeConfigFile::SetOverlayRoots(std::move(roots));
}

// Riivolution's own format (Dolphin reads and writes the same): version 2, one line per option.
bool SaveChoices(const Mod& mod) {
    const fs::path path = ConfigXmlPath(mod.root);
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    if (!out) return false;
    out << "<riivolution version=\"2\">\n";
    for (const ModOption& o : mod.options) {
        out << "  <option id=\"" << XmlAttr(o.id) << "\" default=\"" << o.choice << "\" />\n";
    }
    out << "</riivolution>\n";
    return static_cast<bool>(out);
}

}  // namespace nsmbw_mod_config
