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

// Unpacks a .zip into dest: the recomps' Windows packages and the mods (an AppImage unpacks itself).
// strip: a leading folder whose contents go to dest ("mkw-recomp/"); entries outside it are skipped. "*/": the one
// folder every entry is in, when there is one. Refuses any entry that would land outside dest (absolute, "..", a link).
// Keeps Unix permissions (executables) from the archive on Linux. on_progress: bytes written so far.
ExtractResult ExtractArchive(const std::filesystem::path &archive, const std::filesystem::path &dest, const std::string &strip,
                             const std::function<void(uint64_t bytes)> &on_progress, const std::atomic<bool> &cancel);

} // namespace infinity::core::system
