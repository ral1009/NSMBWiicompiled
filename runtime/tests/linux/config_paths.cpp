#include "runtime_config.h"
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
        std::cout << "Linux XDG and disc configuration paths passed.\n";
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
