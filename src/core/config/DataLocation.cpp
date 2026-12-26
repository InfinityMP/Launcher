#include "core/config/DataLocation.h"

#include <cstdio>
#include <fstream>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include "core/config/IniFile.h"
#include "core/platform/Candidate.h"
#include "core/platform/Paths.h"

namespace infinity::core::config {

namespace fs = std::filesystem;

namespace {

fs::path Normal(const fs::path &p) {
    std::error_code ec;
    const fs::path abs = fs::absolute(p, ec);
    return (ec ? p : abs).lexically_normal();
}

// a inside b (or the same folder)
bool Within(const fs::path &a, const fs::path &b) {
    const fs::path rel = Normal(a).lexically_relative(Normal(b));
    return !rel.empty() && *rel.begin() != "..";
}

uint64_t SizeOf(const fs::path &folder) {
    uint64_t total = 0;
    std::error_code ec;
    for (auto it = fs::recursive_directory_iterator(folder, ec); !ec && it != fs::recursive_directory_iterator(); it.increment(ec))
        if (it->is_regular_file(ec)) total += it->file_size(ec);
    return total;
}

struct Mover {
    const std::function<void(const DataMoveProgress &)> &report;
    DataMoveProgress progress;
    std::string error;
    bool copy_only = false; // MoveWhole across disks: nothing removed until all of it is there

    void Tell(const fs::path &file) {
        progress.file = platform::ToUtf8(file.filename());
        if (report) report(progress);
    }

    // from's bytes to to: a large file (a game's package) in pieces, told as they go
    void Copy(const fs::path &from, const fs::path &to, uint64_t size, std::error_code &ec) {
        if (size < (64ull << 20)) {
            fs::copy_file(from, to, fs::copy_options::none, ec);
            return;
        }
        std::ifstream in(from, std::ios::binary);
        std::ofstream out(to, std::ios::binary | std::ios::trunc);
        std::vector<char> piece(8u << 20);
        const uint64_t before = progress.done;
        while (in && out) {
            in.read(piece.data(), static_cast<std::streamsize>(piece.size()));
            if (in.gcount() <= 0) break;
            out.write(piece.data(), in.gcount());
            progress.done += static_cast<uint64_t>(in.gcount());
            if (report) report(progress);
        }
        progress.done = before; // File counts it
        out.close();
        if (!out || in.bad()) ec = std::make_error_code(std::errc::io_error);
        else fs::permissions(to, fs::status(from, ec).permissions(), ec);
    }

    // one file: a rename on the same disk; else a copy (its size checked), then the original removed
    bool File(const fs::path &from, const fs::path &to) {
        std::error_code ec;
        const uint64_t size = fs::file_size(from, ec);
        Tell(from);
        if (fs::exists(to, ec)) { // the folder has its own: it stays, the moved one is dropped
            fs::remove(from, ec);
            progress.done += size;
            return true;
        }
        if (!copy_only) fs::rename(from, to, ec);
        if (copy_only || ec) {
            ec.clear();
            Copy(from, to, size, ec);
            if (ec || fs::file_size(to, ec) != size) {
                error = platform::ToUtf8(to) + " could not be written" + (ec ? ": " + ec.message() : std::string());
                fs::remove(to, ec);
                return false;
            }
            if (!copy_only) fs::remove(from, ec);
        }
        progress.done += size;
        return true;
    }

    bool Folder(const fs::path &from, const fs::path &to) {
        std::error_code ec;
        fs::create_directories(to, ec);
        if (ec) {
            error = platform::ToUtf8(to) + " could not be made: " + ec.message();
            return false;
        }
        std::vector<fs::directory_entry> entries;
        for (auto it = fs::directory_iterator(from, ec); !ec && it != fs::directory_iterator(); it.increment(ec)) entries.push_back(*it);
        if (ec) {
            error = platform::ToUtf8(from) + " could not be read: " + ec.message();
            return false;
        }
        for (const fs::directory_entry &e : entries) {
            const fs::path dest = to / e.path().filename();
            if (e.is_directory(ec) && !e.is_symlink(ec)) {
                // a whole folder in one rename when the new place has none of it
                if (!copy_only && !fs::exists(dest, ec)) {
                    const uint64_t bytes = SizeOf(e.path());
                    Tell(e.path());
                    fs::rename(e.path(), dest, ec);
                    if (!ec) {
                        progress.done += bytes;
                        continue;
                    }
                    ec.clear(); // another disk: file by file
                }
                if (!Folder(e.path(), dest)) return false;
                if (!copy_only) fs::remove(e.path(), ec);
            } else if (!File(e.path(), dest)) {
                return false;
            }
        }
        return true;
    }
};

} // namespace

const char *DataIni() { return platform::Candidate() ? "infinity-preview.ini" : "infinity.ini"; }

fs::path PortableDataFolder(const fs::path &program_dir) { return program_dir / (platform::Candidate() ? "data-preview" : "data"); }

namespace {

constexpr std::string_view kDataIniText =
    "; Infinity Launcher: where it keeps its data (settings, the games list, logs, caches and downloads).\n"
    "; Settings > Data changes this for you. The launcher makes this file when there is none, and an update never\n"
    "; replaces it.\n"
    ";\n"
    ";   location = user       your user folder (Windows: %LOCALAPPDATA%\\Infinity\\Launcher,\n"
    ";                         Linux: ~/.local/share/infinity-launcher)\n"
    ";   location = portable   the \"data\" folder beside the launcher: it travels with it\n"
    ";   folder = <a folder>   a folder of its own (relative paths start at the launcher's folder)\n"
    ";\n"
    "; Starting the launcher with --data-folder <folder> uses that folder instead of this file.\n"
    "\n"
    "[data]\n";

// The comments of a new file, naming the folders this launcher uses.
std::string DataIniText() {
    std::string text(kDataIniText);
    if (!platform::Candidate()) return text;
    for (const auto &[from, to] : {std::pair<std::string_view, std::string_view>{"Infinity\\Launcher,", "Infinity\\Launcher Preview,"},
                                   {"share/infinity-launcher)", "share/infinity-launcher-preview)"},
                                   {"the \"data\" folder", "the \"data-preview\" folder"}})
        if (const size_t at = text.find(from); at != std::string::npos) text.replace(at, from.size(), to);
    return text;
}

// The launcher's data is in the portable folder already: its library or its settings are there.
bool HasPortableData(const fs::path &program_dir) {
    std::error_code ec;
    const fs::path data = PortableDataFolder(program_dir);
    return fs::is_regular_file(data / "library.json", ec) || fs::is_regular_file(data / "settings.json", ec);
}

} // namespace

bool EnsureDataIni(const fs::path &program_dir) {
    if (program_dir.empty()) return false;
    const fs::path file = program_dir / DataIni();
    std::error_code ec;
    if (!fs::exists(file, ec)) {
        IniFile ini = IniFile::Parse(DataIniText());
        ini.Set("location", HasPortableData(program_dir) ? "portable" : "user", "data");
        return ini.Save(file);
    }
    auto ini = IniFile::Load(file);
    if (!ini) return false;
    bool added = false;
    // where the data is: the default (the user's folder) where the file says nothing of it
    if (!ini->Get("location") && !ini->Get("folder")) {
        ini->Set("location", HasPortableData(program_dir) ? "portable" : "user", "data");
        added = true;
    }
    return !added || ini->Save(file);
}

DataFolder ResolveDataFolder(const fs::path &flag, const fs::path &program_dir) {
    DataFolder d;
    if (!flag.empty()) {
        d.folder = Normal(flag), d.place = DataPlace::Custom, d.fixed = true, d.from = "--data-folder";
        return d;
    }
    if (const fs::path env = platform::EnvPath("INFINITY_DATA_DIR"); !env.empty()) {
        d.folder = Normal(env), d.place = DataPlace::Custom, d.fixed = true, d.from = "INFINITY_DATA_DIR";
        return d;
    }
    d.folder = platform::UserLauncherDataDir();
    if (program_dir.empty()) return d;
    std::error_code ec;
    if (!fs::is_regular_file(program_dir / DataIni(), ec)) return d;
    const auto ini = IniFile::Load(program_dir / DataIni());
    if (!ini) return d;
    d.from = DataIni();
    if (const auto folder = ini->Get("folder"); folder && !folder->empty()) {
        const fs::path f = platform::FromUtf8(*folder);
        d.folder = Normal(f.is_absolute() ? f : program_dir / f), d.place = DataPlace::Custom;
    } else if (const auto location = ini->Get("location"); location && *location == "portable") {
        d.folder = Normal(PortableDataFolder(program_dir)), d.place = DataPlace::Portable;
    }
    return d;
}

bool CanBePortable(const fs::path &program_dir) {
    if (program_dir.empty()) return false;
    std::error_code ec;
    const fs::path probe = program_dir / ".infinity-write-probe";
    {
        std::FILE *f = nullptr;
#ifdef _WIN32
        f = _wfopen(probe.c_str(), L"wb");
#else
        f = std::fopen(probe.c_str(), "wb");
#endif
        if (!f) return false;
        std::fclose(f);
    }
    fs::remove(probe, ec);
    return true;
}

bool RequestDataMove(const fs::path &program_dir, DataPlace to, const fs::path &from, std::string *error) {
    auto ini = IniFile::Load(program_dir / DataIni());
    if (!ini) {
        if (error) *error = platform::ToUtf8(program_dir / DataIni()) + " cannot be read";
        return false;
    }
    ini->Remove("folder");
    ini->Set("location", to == DataPlace::Portable ? "portable" : "user", "data");
    ini->Set("move_from", platform::ToUtf8(Normal(from)), "data");
    if (!ini->Save(program_dir / DataIni())) {
        if (error) *error = platform::ToUtf8(program_dir / DataIni()) + " cannot be written";
        return false;
    }
    return true;
}

bool MoveFolder(const fs::path &from, const fs::path &to, const std::function<void(const DataMoveProgress &)> &progress,
                std::string *error) {
    std::error_code ec;
    if (!fs::is_directory(from, ec)) return true; // nothing there yet
    if (Within(to, from) || Within(from, to)) {
        if (error) *error = "one folder is inside the other";
        return false;
    }
    Mover m{progress, {}, {}};
    m.progress.total = SizeOf(from);
    if (!m.Folder(from, to)) {
        if (error) *error = m.error;
        return false;
    }
    m.progress.done = m.progress.total;
    if (progress) progress(m.progress);
    fs::remove_all(from, ec);
    return true;
}

bool MoveWhole(const fs::path &from, const fs::path &to, const std::function<void(const DataMoveProgress &)> &progress, std::string *error) {
    std::error_code ec;
    if (fs::is_regular_file(from, ec)) {
        if (fs::exists(to, ec)) {
            if (error) *error = platform::ToUtf8(to) + " is there already";
            return false;
        }
        fs::create_directories(to.parent_path(), ec);
        Mover one{progress, {}, {}};
        one.progress.total = fs::file_size(from, ec);
        if (one.File(from, to)) return true;
        if (error) *error = one.error;
        return false;
    }
    if (!fs::is_directory(from, ec)) {
        if (error) *error = platform::ToUtf8(from) + " is not there";
        return false;
    }
    if (Within(to, from) || Within(from, to)) {
        if (error) *error = "one folder is inside the other";
        return false;
    }
    if (fs::exists(to, ec) && !fs::is_empty(to, ec)) {
        if (error) *error = platform::ToUtf8(to) + " already has files";
        return false;
    }
    const uint64_t total = SizeOf(from);
    fs::remove(to, ec); // an empty folder there
    fs::create_directories(to.parent_path(), ec);
    ec.clear();
    fs::rename(from, to, ec); // the same disk: at once
    if (!ec) {
        if (progress) progress(DataMoveProgress{total, total, platform::ToUtf8(from.filename())});
        return true;
    }
    Mover m{progress, {}, {}, true};
    m.progress.total = total;
    if (!m.Folder(from, to)) {
        fs::remove_all(to, ec); // the copy half made; the original is whole
        if (error) *error = m.error;
        return false;
    }
    fs::remove_all(from, ec);
    return true;
}

bool FinishDataMove(const fs::path &program_dir, const std::function<void(const DataMoveProgress &)> &progress, std::string *error,
                    fs::path *stayed) {
    std::error_code ec;
    if (program_dir.empty() || !fs::is_regular_file(program_dir / DataIni(), ec)) return true;
    auto ini = IniFile::Load(program_dir / DataIni());
    if (!ini) return true;
    const auto from = ini->Get("move_from");
    if (!from || from->empty()) return true;
    const fs::path source = platform::FromUtf8(*from);
    DataFolder to; // where it goes: what the file says (the command line and the environment aside)
    to.folder = platform::UserLauncherDataDir();
    if (const auto folder = ini->Get("folder"); folder && !folder->empty()) to.folder = Normal(program_dir / platform::FromUtf8(*folder));
    else if (const auto location = ini->Get("location"); location && *location == "portable") to.folder = Normal(PortableDataFolder(program_dir));
    if (!fs::exists(source, ec) || fs::equivalent(source, to.folder, ec) || Normal(source) == Normal(to.folder)) {
        ini->Remove("move_from");
        ini->Save(program_dir / DataIni());
        return true;
    }
    if (!MoveFolder(source, to.folder, progress, error)) {
        if (stayed) *stayed = source;
        return false;
    }
    ini->Remove("move_from");
    if (!ini->Save(program_dir / DataIni())) {
        if (error) *error = platform::ToUtf8(program_dir / DataIni()) + " cannot be written";
        return false;
    }
    return true;
}

} // namespace infinity::core::config