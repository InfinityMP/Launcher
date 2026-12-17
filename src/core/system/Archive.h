#pragma once

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace infinity::core::system {

struct ExtractResult {
    bool ok = false;
    std::string error;
    uint64_t files = 0, bytes = 0;
};

// Unpacks a .zip into dest (the recomps' Windows packages; their Linux builds are AppImages, not unpacked). strip: a leading folder whose contents go to dest ("mkw-recomp/"); entries
// outside it are skipped. Refuses any entry that would land outside dest (absolute, "..", a link pointing out).
// Keeps Unix permissions (executables) from the archive on Linux. on_progress: bytes written so far.
ExtractResult ExtractArchive(const std::filesystem::path &archive, const std::filesystem::path &dest, const std::string &strip,
                             const std::function<void(uint64_t bytes)> &on_progress, const std::atomic<bool> &cancel);

} // namespace infinity::core::system
