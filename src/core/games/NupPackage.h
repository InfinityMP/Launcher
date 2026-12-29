#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace infinity::core::games {

// A Switch 2 game's .nup package: one title (the base game, or an update) or several stacked in it. The format, and how a
// package is written and compared with what it was made of, are nupmngr's (https://github.com/anarqz/nupmngr, by anarqz),
// rewritten in C++. File data is copied as it is stored: nothing is decompressed, re-encoded or left out.

struct NupTitle {
    uint64_t id = 0;
    uint32_t version = 0; // 0: the base game
    uint32_t root = 0;    // its folder in the table of contents
    uint64_t meta_at = 0, meta_size = 0;
};

struct NupFile {
    std::string path;                   // "romfs/Course/x.szs"
    uint64_t size = 0, at = 0, stored = 0;
    std::array<uint8_t, 32> sha256{};   // of its content
    uint8_t codec = 0;                  // 1: zstd
};

// The titles of a package, oldest first: a few small reads, whatever its size. nullopt: it is no package, or is cut short.
std::optional<std::vector<NupTitle>> ListNup(const std::filesystem::path &nup);

// A title of a package that is there, for another one to be made with.
struct NupPick {
    std::filesystem::path from;
    NupTitle title;
};

struct NupProgress {
    enum class Step { Read, Write, Check } step = Step::Read;
    uint64_t done = 0, total = 0; // bytes, of that step
};
using NupProgressHandler = std::function<void(const NupProgress &)>;

// Writes a package of these titles to file, and reads it back: every file and every byte is compared with what it came
// from. false, with nothing left at file, when it was cancelled ("cancelled") or something is wrong ("nup-read" a package
// it is made of, "disk", "nup-check" what was written is not the same). Blocking; call from a worker.
struct NupFault {
    std::string code, detail;
};
bool MakeNup(const std::filesystem::path &file, const std::vector<NupPick> &titles, const NupProgressHandler &progress,
             const std::atomic<bool> &cancel, NupFault *fault);

} // namespace infinity::core::games
