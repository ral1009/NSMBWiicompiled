#include "disc_version.h"
#include "game_library.h"
#include <filesystem>
#include <fstream>
#include <iostream>
#include <cstdlib>

int main(int argc, char** argv) {
    namespace fs = std::filesystem;
    if (argc != 4) return 1;
    auto temp = (fs::temp_directory_path() / "nsmbw-loader-XXXXXX").string();
    if (!mkdtemp(temp.data())) return 2;
    const fs::path dir(temp);
    struct Cleanup { fs::path path; ~Cleanup() { std::error_code ec; fs::remove_all(path, ec); } } cleanup{dir};
    auto expectError = [](const fs::path& library, const std::string& message) {
        try { NsmbwLinuxRunGameLibrary(library); }
        catch (const std::runtime_error& e) { return std::string(e.what()).find(message) != std::string::npos; }
        return false;
    };
    // Actual ELF fixtures: the return codes identify which library was loaded.
    fs::copy_file(argv[1], dir / "NSMBWCompiled-E1-compat.so");
    fs::copy_file(argv[2], dir / "NSMBWCompiled-E2-compat.so");
    if (NsmbwLinuxRunGameLibrary(NsmbwLinuxGameLibrary(dir, "E1", false)) != 37) return 3;
    if (NsmbwLinuxRunGameLibrary(NsmbwLinuxGameLibrary(dir, "E2", false)) != 42) return 4;
    if (NsmbwLinuxRunGameLibrary(NsmbwLinuxGameLibrary(dir, "E2", true)) != 42) return 5;
    fs::copy_file(argv[1], dir / "NSMBWCompiled-E2.so");
    // A fixture stands in for the faster library; this tests selection, not ISA safety.
    if (NsmbwLinuxRunGameLibrary(NsmbwLinuxGameLibrary(dir, "E2", true)) != 37) return 6;
    if (NsmbwLinuxRunGameLibrary(NsmbwLinuxGameLibrary(dir, "E2", false)) != 42) return 7;
    if (!expectError(dir / "not-present.so", "Could not load")) return 8;
    std::ofstream(dir / "invalid.so") << "not ELF";
    if (!expectError(dir / "invalid.so", "Could not load")) return 9;
    if (!expectError(fs::absolute(argv[3]), "Missing NsmbwGameMain export")) return 10;
    std::cout << "Native Linux ELF loader: exact revision/ISA selection, successful calls, and error paths PASS\n";
    return 0;
}
