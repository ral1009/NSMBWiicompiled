#include "runtime_config.h"
#include "nsmbw_menu_font_path.h"
#include <filesystem>
#include <iostream>
#include <stdexcept>

namespace fs = std::filesystem;
namespace Config = RuntimeConfigFile;

void Check(bool condition, const char* message) {
    if (!condition) throw std::runtime_error(message);
}

int main(int argc, char** argv) {
    // The test driver gives us an isolated temporary directory, even when a developer
    // runs CTest from a portable game installation or with an unusual XDG environment.
    if (argc != 2) return 1;
    try {
        const fs::path base = fs::absolute(argv[1]);
        const auto home = base / "home";
        const auto data = base / "xdg data";
        fs::create_directories(base / "other working directory");
        Check(setenv("HOME", home.c_str(), 1) == 0, "set HOME");
        Check(setenv("XDG_DATA_HOME", "relative-data", 1) == 0, "set relative XDG_DATA_HOME");
        const auto fallback = home / ".local/share/WiiCompiled";
        Check(Config::ApplicationDataDirectory() == fallback, "relative XDG_DATA_HOME was not ignored");
        Check(unsetenv("XDG_DATA_HOME") == 0, "unset XDG_DATA_HOME");
        Check(Config::ApplicationDataDirectory() == fallback, "missing XDG fallback");
        Check(setenv("XDG_DATA_HOME", data.c_str(), 1) == 0, "set absolute XDG_DATA_HOME");
        Check(Config::ApplicationDataDirectory() == data / "WiiCompiled", "absolute XDG location");
        Config::EnsureConfigFile();
        const auto config = data / "WiiCompiled/Config.toml";
        Check(fs::is_regular_file(config), "config not created");
        const std::string disc = "disc with spaces/\"quoted\"/日本語";
        Check(Config::WriteSetting("paths", "dvd_root", Config::FormatString(disc)), "write disc setting");
        const auto expected = config.parent_path() / fs::path(disc);
        Check(Config::ResolvedDvdRoot() == expected, "disc path did not round-trip");
        fs::current_path(base / "other working directory");
        Check(Config::ResolvedDvdRoot() == expected, "disc changed with working directory");
        Check(setenv("XDG_DATA_HOME", "relative-data", 1) == 0, "reset relative XDG_DATA_HOME");
        Check(Config::ApplicationDataDirectory() == fallback, "relative XDG changed with working directory");
        Check(Config::ParseLanguageCode("ja-JP") == Config::kLanguageJapanese, "Japanese SDK language code");
        Check(Config::ParseLanguageCode("nonsense") == Config::kLanguageUnknown, "Unknown language sentinel");
        Check(Config::ParseLanguageCode("en-US") == Config::kLanguageEnglish, "English language unchanged");
        Check(std::string(Config::LanguageTag(0)) == "ja", "Japanese language tag");
        const auto jdisc = base / "japanese disc";
        fs::create_directories(jdisc / "files/JP/Message");
        std::ofstream(jdisc / "files/JP/Message/Message.arc").put('x');
        Check(Config::ScanDiscLanguages(jdisc) == std::vector<uint8_t>{Config::kLanguageJapanese}, "Japanese-only disc languages");
        const auto jfiles = jdisc / "files";
        fs::create_directories(jfiles / "JP/Font");
        Check(nsmbw_menu_art::FindFontDirectory(jfiles, "Eng", true) == jfiles / "JP/Font", "Japanese font directory");
        Check(nsmbw_menu_art::FindFontDirectory(jfiles, "Eng", false) == jfiles / "JP/Font", "Japanese-only fallback");
        fs::create_directories(jfiles / "EU/FraEU/Font");
        fs::create_directories(jfiles / "US/EngUS/Font");
        Check(nsmbw_menu_art::FindFontDirectory(jfiles, "Eng", true) == jfiles / "JP/Font", "Prefer actual Japanese fonts");
        Check(nsmbw_menu_art::FindFontDirectory(jfiles, "Fra", false) == jfiles / "EU/FraEU/Font", "Preserve PAL language fonts");
        Check(nsmbw_menu_art::FindFontDirectory(jfiles, "Spa", false) == jfiles / "US/EngUS/Font", "Preserve English fallback");
        Check(Config::ParseLanguageCode("ko-KR") == 9, "Korean SDK code");
        Check(Config::ParseLanguageCode("Korean") == Config::kLanguageKorean, "Korean name");
        Check(std::string(Config::LanguageTag(9)) == "ko", "Korean tag");
        const auto kdisc = base / "korean disc";
        fs::create_directories(kdisc / "files/KR/Message");
        std::ofstream(kdisc / "files/KR/Message/Message.arc").put('x');
        Check(Config::ScanDiscLanguages(kdisc) == std::vector<uint8_t>{9}, "Korean-only disc language");
        const auto kfiles = kdisc / "files";
        fs::create_directories(kfiles / "EU/EngEU/Font");
        Check(nsmbw_menu_art::FindFontDirectory(kfiles, "Kor", false, true) == kfiles / "KR/Font", "No foreign Korean fallback");
        fs::create_directories(kfiles / "KR/Font");
        Check(nsmbw_menu_art::FindFontDirectory(kfiles, "Kor", false, true) == kfiles / "KR/Font", "Korean font path");
        Check(Config::ParseLanguageCode("zh-TW") == 8, "Traditional Chinese SDK code");
        Check(Config::ParseLanguageCode("Traditional Chinese") == Config::kLanguageTraditionalChinese, "Traditional Chinese name");
        Check(std::string(Config::LanguageTag(8)) == "zh-TW", "Taiwan language tag");
        const auto wdisc = base / "taiwan disc";
        fs::create_directories(wdisc / "files/TW/Message");
        std::ofstream(wdisc / "files/TW/Message/Message.arc").put('x');
        Check(Config::ScanDiscLanguages(wdisc) == std::vector<uint8_t>{8}, "Taiwan-only disc language");
        const auto wfiles = wdisc / "files";
        fs::create_directories(wfiles / "KR/Font");
        Check(nsmbw_menu_art::FindFontDirectory(wfiles, "TW", false, false, true) == wfiles / "TW/Font", "No Korean fallback");
        fs::create_directories(wfiles / "TW/Font");
        Check(nsmbw_menu_art::FindFontDirectory(wfiles, "TW", false, false, true) == wfiles / "TW/Font", "Taiwan font path");
        std::cout << "Linux XDG and disc configuration paths passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
