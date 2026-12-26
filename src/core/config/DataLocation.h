#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>

namespace infinity::core::config {

// Where the launcher keeps its data (settings, the library list, logs, caches, downloads), as infinity.ini beside it
// says:
//
//   [data]
//   location = user       ; the user's folder (Windows %LOCALAPPDATA%\Infinity\Launcher, Linux ~/.local/share/...)
//   location = portable   ; the "data" folder beside the launcher (it travels with it: a USB stick, another disk)
//   folder = D:\Infinity  ; or a folder of its own (relative: from the launcher's folder)
//
// --data-folder <folder> and INFINITY_DATA_DIR (tests, screenshots) come before it; without either, or without the
// file, the user's folder.
enum class DataPlace { User, Portable, Custom };

struct DataFolder {
    std::filesystem::path folder;
    DataPlace place = DataPlace::User;
    bool fixed = false;       // the command line or the environment chose it: Settings cannot change it
    std::string from;         // "--data-folder", "INFINITY_DATA_DIR", "infinity.ini" or "" (the default)
};

// A release candidate reads a file and a portable folder of its own, "infinity-preview.ini" and "data-preview": unpacked over the
// finished launcher, or installed in its place, it leaves that one's data alone.
const char *DataIni();

// infinity.ini beside the launcher, at every start before it is read. None there: a new one, with its choices in
// comments: the user's folder, or portable when a portable "data" folder already holds the launcher's data (a file
// lost, the data kept where it is). One there keeps every line, and gets only the options this version adds that it
// lacks, each at a value that changes nothing. No package brings one, so copying a new launcher over an old one never
// touches it. false when it cannot be written (a read-only folder: the defaults apply).
bool EnsureDataIni(const std::filesystem::path &program_dir);

// program_dir: the launcher's folder (an AppImage's: the folder it is in).
DataFolder ResolveDataFolder(const std::filesystem::path &flag, const std::filesystem::path &program_dir);
std::filesystem::path PortableDataFolder(const std::filesystem::path &program_dir); // <program_dir>/data

// The launcher's folder can hold the portable data (it can be written: not Program Files, not a read-only mount).
bool CanBePortable(const std::filesystem::path &program_dir);

// Asks for a move at the next start: infinity.ini says the new place and where the data is now (move_from). Kept
// keys and comments stay. false with error when the file cannot be written.
bool RequestDataMove(const std::filesystem::path &program_dir, DataPlace to, const std::filesystem::path &from,
                     std::string *error);

struct DataMoveProgress {
    uint64_t done = 0, total = 0; // bytes
    std::string file;             // being moved
};

// At the start, before anything is opened in it: the data infinity.ini's move_from names goes to the folder it
// resolves to (a rename when the disk is the same; else copied, checked by size, then removed), and move_from is
// taken out of the file. Files already in the new folder are kept (the newer of the two settings is not guessed: the
// moved one wins only where the folder has none). Nothing asked: true. false with error (the data stays where it was,
// and the file keeps asking).
// stayed: where the data still is when it fails.
bool FinishDataMove(const std::filesystem::path &program_dir, const std::function<void(const DataMoveProgress &)> &progress,
                    std::string *error, std::filesystem::path *stayed = nullptr);

// Every file of from into to (see FinishDataMove): the launcher's data.
bool MoveFolder(const std::filesystem::path &from, const std::filesystem::path &to,
                const std::function<void(const DataMoveProgress &)> &progress, std::string *error);

// A whole folder (a game), or one file, to a place that has none of it: one rename on the same disk; else all of it copied (each
// file's size checked) and only then the original removed. A failure leaves the original whole and nothing at to.
bool MoveWhole(const std::filesystem::path &from, const std::filesystem::path &to,
               const std::function<void(const DataMoveProgress &)> &progress, std::string *error);


} // namespace infinity::core::config