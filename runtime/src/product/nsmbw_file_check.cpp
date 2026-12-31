// Is a file of this download damaged? Asked only after a crash (2026-12-30, GitHub issue 47).
//
// That player's game crashed at every start with registers that made no sense: four bytes written two
// bytes too far along. Changing one bit of one instruction in the published 0.4.0 DLL (a store's offset,
// 4 -> 6) reproduces the log register for register. Nothing in the log could tell that from a bug.
#include "nsmbw_file_check.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#endif

namespace nsmbw_file_check {

std::string DamagedFile() noexcept try {
#ifdef _WIN32
    wchar_t exe[MAX_PATH] = {};
    if (GetModuleFileNameW(nullptr, exe, MAX_PATH) == 0) return {};  // the launcher: the package's folder
    const std::filesystem::path dir = std::filesystem::path(exe).parent_path();
    std::ifstream list(dir / "checksums.txt");
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    if (BCryptOpenAlgorithmProvider(&algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) return {};
    std::string expected, name;
    const auto buffer = std::make_unique<char[]>(1 << 20);  // heap: guest fibers have small stacks
    while (list >> expected && std::getline(list >> std::ws, name)) {
        while (!name.empty() && name.back() == '\r') name.pop_back();
        BCRYPT_HASH_HANDLE hash = nullptr;
        if (BCryptCreateHash(algorithm, &hash, nullptr, 0, nullptr, 0, 0) != 0) return {};
        std::ifstream file(dir / name, std::ios::binary);
        const bool opened = file.is_open();
        while (file.read(buffer.get(), 1 << 20) || file.gcount() > 0) {
            BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.get()), ULONG(file.gcount()), 0);
        }
        unsigned char digest[32] = {};
        BCryptFinishHash(hash, digest, sizeof(digest), 0);
        BCryptDestroyHash(hash);
        if (!opened) continue;  // locked or removed: not evidence of damage
        char actual[65] = {};
        for (int i = 0; i < 32; ++i) std::snprintf(actual + i * 2, 3, "%02x", digest[i]);
        if (_stricmp(actual, expected.c_str()) != 0) return name;
    }
#endif
    return {};
} catch (...) {
    return {};
}

}  // namespace nsmbw_file_check
