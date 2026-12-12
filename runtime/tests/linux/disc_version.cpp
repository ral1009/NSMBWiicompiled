#include "disc_version.h"
#include "nsmbw_va.h"
#include <iostream>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <cstdlib>
int main() {
    char p[8] = {'S','M','N','P','0','1',0,1};
    char e[8] = {'S','M','N','E','0','1',0,1};
    if (NsmbwLinuxDiscVersion(p) != "P1" || NsmbwLinuxDiscVersion(e) != "E1") return 1;
    e[7] = 2;
    if (NsmbwLinuxDiscVersion(e) != "E2" || std::strstr(NsmbwLinuxDiscLabel("E2"), "revision 2") == nullptr) return 2;
    char j[8] = {'S','M','N','J','0','1',0,2};
    if (NsmbwLinuxDiscVersion(j) != "J2") return 13;
    j[7] = 1;
    if (NsmbwLinuxDiscVersion(j) != "J1") return 14;
    j[7] = 0;
    try { NsmbwLinuxDiscVersion(j); return 32; } catch (const std::runtime_error&) {}
    #if defined(NSMBW_VERSION_J1)
    static_assert(NSMBW_BY_J1(1,2) == 2);
    static_assert(NSMBW_BY_J2(1,2) == 1);
    #else
    static_assert(NSMBW_BY_J1(1,2) == 1);
    #endif
    #if defined(NSMBW_VERSION_J2)
    static_assert(NSMBW_BY_J2(1,2) == 2);
    #else
    static_assert(NSMBW_BY_J2(1,2) == 1);
    #endif
    p[7] = 2;
    if (NsmbwLinuxDiscVersion(p) != "P2") return 3;
    p[7] = 3;
    try { NsmbwLinuxDiscVersion(p); return 17; } catch (const std::runtime_error&) {}
    #if defined(NSMBW_VERSION_P2)
    static_assert(NSMBW_BY_P2(1,2) == 2);
    #else
    static_assert(NSMBW_BY_P2(1,2) == 1);
    #endif
    char k[8] = {'S','M','N','K','0','1',0,0};
    if (NsmbwLinuxDiscVersion(k) != "K") return 20;
    k[7] = 1;
    try { NsmbwLinuxDiscVersion(k); return 21; } catch (const std::runtime_error&) {}
    #if defined(NSMBW_VERSION_K)
    static_assert(NSMBW_BY_K(1,2) == 2);
    #else
    static_assert(NSMBW_BY_K(1,2) == 1);
    #endif
    char w[8] = {'S','M','N','W','0','1',0,0};
    if (NsmbwLinuxDiscVersion(w) != "W") return 26;
    w[7] = 1;
    try { NsmbwLinuxDiscVersion(w); return 27; } catch (const std::runtime_error&) {}
    #if defined(NSMBW_VERSION_W)
    static_assert(NSMBW_BY_W(1,2) == 2);
    static_assert(NSMBW_BY_K(1,2) == 1);
    #else
    static_assert(NSMBW_BY_W(1,2) == 1);
    #endif
    e[7] = 3;
    try { NsmbwLinuxDiscVersion(e); return 4; } catch (const std::runtime_error&) {}
    #if defined(NSMBW_VERSION_E2)
    static_assert(NSMBW_BY_VERSION(2,1) == 1);
    static_assert(NSMBW_BY_REVISION(10,20,30) == 30);
    #elif defined(NSMBW_VERSION_E1)
    static_assert(NSMBW_BY_VERSION(2,1) == 1);
    static_assert(NSMBW_BY_REVISION(10,20,30) == 20);
    #else
    static_assert(NSMBW_BY_VERSION(2,1) == 2);
    static_assert(NSMBW_BY_REVISION(10,20,30) == 10);
    #endif
    namespace fs = std::filesystem;
    auto temp = (fs::temp_directory_path() / "nsmbw-versions-XXXXXX").string();
    if (!mkdtemp(temp.data())) return 5;
    const fs::path dir(temp);
    struct Cleanup { fs::path dir; ~Cleanup() { std::error_code ec; fs::remove_all(dir, ec); } } cleanup{dir};
    auto touch = [&](const char* filename) { std::ofstream(dir / filename).put('x'); };
    touch("NSMBWCompiled-P1-compat.so");
    touch("NSMBWCompiled-E1-compat.so");
    if (NsmbwLinuxGameLibrary(dir, "P1", false).filename() != "NSMBWCompiled-P1-compat.so") return 6;
    if (NsmbwLinuxGameLibrary(dir, "E1", true).filename() != "NSMBWCompiled-E1-compat.so") return 7;
    try { NsmbwLinuxGameLibrary(dir, "E2", true); return 8; } catch (const std::runtime_error&) {}
    touch("NSMBWCompiled-E2.so");
    try { NsmbwLinuxGameLibrary(dir, "E2", false); return 9; } catch (const std::runtime_error&) {}
    if (NsmbwLinuxGameLibrary(dir, "E2", true).filename() != "NSMBWCompiled-E2.so") return 10;
    touch("NSMBWCompiled-E2-compat.so");
    if (NsmbwLinuxGameLibrary(dir, "E2", false).filename() != "NSMBWCompiled-E2-compat.so") return 11;
    if (NsmbwLinuxGameLibrary(dir, "E2", true).filename() != "NSMBWCompiled-E2.so") return 12;
    try { NsmbwLinuxGameLibrary(dir, "J2", true); return 15; } catch (const std::runtime_error&) {}
    touch("NSMBWCompiled-J2-compat.so");
    try { NsmbwLinuxGameLibrary(dir, "J1", true); return 33; } catch (const std::runtime_error&) {}
    touch("NSMBWCompiled-J1-compat.so");
    if (NsmbwLinuxGameLibrary(dir, "J1", false).filename() != "NSMBWCompiled-J1-compat.so") return 34;
    if (NsmbwLinuxGameLibrary(dir, "J2", false).filename() != "NSMBWCompiled-J2-compat.so") return 16;
    try { NsmbwLinuxGameLibrary(dir, "P2", true); return 18; } catch (const std::runtime_error&) {}
    touch("NSMBWCompiled-P2-compat.so");
    if (NsmbwLinuxGameLibrary(dir, "P2", false).filename() != "NSMBWCompiled-P2-compat.so") return 19;
    try { NsmbwLinuxGameLibrary(dir, "K", true); return 22; } catch (const std::runtime_error&) {}
    touch("NSMBWCompiled-K.so");
    try { NsmbwLinuxGameLibrary(dir, "K", false); return 23; } catch (const std::runtime_error&) {}
    if (NsmbwLinuxGameLibrary(dir, "K", true).filename() != "NSMBWCompiled-K.so") return 24;
    touch("NSMBWCompiled-K-compat.so");
    if (NsmbwLinuxGameLibrary(dir, "K", false).filename() != "NSMBWCompiled-K-compat.so") return 25;
    try { NsmbwLinuxGameLibrary(dir, "W", true); return 28; } catch (const std::runtime_error&) {}
    touch("NSMBWCompiled-W.so");
    try { NsmbwLinuxGameLibrary(dir, "W", false); return 29; } catch (const std::runtime_error&) {}
    if (NsmbwLinuxGameLibrary(dir, "W", true).filename() != "NSMBWCompiled-W.so") return 30;
    touch("NSMBWCompiled-W-compat.so");
    if (NsmbwLinuxGameLibrary(dir, "W", false).filename() != "NSMBWCompiled-W-compat.so") return 31;
    return 0;
}
