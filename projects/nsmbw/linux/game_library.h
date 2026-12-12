#pragma once
// Shared by the native Linux launcher and its dependency-free ELF loader test.
// Game libraries own background threads and exit handlers; keep a successful
// load resident until process exit, exactly as the original launcher did.
#include <dlfcn.h>
#include <filesystem>
#include <stdexcept>
#include <string>

inline int NsmbwLinuxRunGameLibrary(const std::filesystem::path& library) {
    void* game = dlopen(library.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!game) {
        const char* error = dlerror();
        throw std::runtime_error("Could not load " + library.string() + ": " + (error ? error : "unknown loader error"));
    }
    dlerror();
    auto entry = reinterpret_cast<int (*)()>(dlsym(game, "NsmbwGameMain"));
    const char* error = dlerror();
    if (error || !entry) {
        // No game entry ran, but a library constructor may have registered
        // exit handlers; retain the original launcher's lifetime policy.
        throw std::runtime_error("Missing NsmbwGameMain export in " + library.string());
    }
    return entry();
}
