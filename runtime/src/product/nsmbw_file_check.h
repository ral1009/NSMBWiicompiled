#pragma once

#include <string>

namespace nsmbw_file_check {
// The first file next to the exe whose contents differ from checksums.txt (written by
// package_nsmbw.ps1), or "" when all match or there is no list (a build that was not packaged).
std::string DamagedFile() noexcept;
}  // namespace nsmbw_file_check
