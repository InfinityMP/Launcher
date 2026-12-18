#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// A launcher update as infinity-updater installs it: the package (a ZIP with the new files and, at its top, an
// optional update.json, or the new program alone), the job the launcher hands over, and the post-install steps a
// release may ask for (files and folders moved, copied, made or removed once its own files are in place).
namespace infinity::core::update {

// The places a post-install step reaches, as update.json names them.
struct UpdateRoots {
    std::filesystem::path install; // {install}: the folder the launcher's program is in
    std::filesystem::path data;    // {data}: the launcher's own data (settings, library, caches, logs)
};

// One post-install step. They run in order, after the new files are in place, and may run again (an update that
// failed after some of them is installed again): a step written so that a second run does no harm.
struct PostInstallStep {
    enum class Op { MakeFolder, Move, Copy, Remove };
    Op op = Op::MakeFolder;
    std::string path;      // make-folder, remove: "{install}/..." or "{data}/..."
    std::string from, to;  // move, copy
    bool optional = false; // move, copy: a source that is not there is no failure
    bool replace = false;  // move: what is at `to` goes first (else a `to` already there fails the step)
};

// update.json: {"format": 1, "version": "0.2.0", "post_install": [{"op": "move", "from": "{data}/a", "to": "{data}/b"},
// {"op": "mkdir", "path": ...}, {"op": "copy", ...}, {"op": "remove", "path": ...}]}.
// A file the player changes, beside the launcher (infinity.ini): an update installs it only where it is missing.
bool IsPlayerFile(const std::string &name);

struct UpdateManifest {
    std::string version;
    std::vector<PostInstallStep> post_install;
};

// nullopt with error when it is not one: a format other than 1, an unknown op, or a path outside the roots (the
// whole file refused: a release never half-applies its steps).
std::optional<UpdateManifest> ParseUpdateManifest(std::string_view json, std::string *error);

// "{install}/a/b" or "{data}/x" made a path under that root: empty when it names no root, is the root itself, or
// holds an absolute part, a drive or "..".
std::filesystem::path ResolveUpdatePath(std::string_view path, const UpdateRoots &roots);

// Runs one step; false with error (English, for the log) when it could not.
bool RunPostInstallStep(const PostInstallStep &step, const UpdateRoots &roots, std::string *error);
// The step as the log and the updater's window say it ("move {data}/a -> {data}/b").
std::string DescribeStep(const PostInstallStep &step);

// A package's file that is the launcher's program, by its name (the release's names, any case): it takes the place
// of the program the job names, whatever that one is called.
bool IsLauncherProgram(std::string_view file_name);

// What the launcher hands infinity-updater (data/updates/job.json).
struct UpdateJob {
    int64_t pid = 0;                        // the launcher to wait for; 0: none
    std::filesystem::path package;          // the checked download: a ZIP, or the program alone
    std::filesystem::path launcher;         // the program it replaces (Windows' .exe, the AppImage, the binary)
    UpdateRoots roots;
    std::string from_version, version;
    bool relaunch = true;                   // the launcher started again once done (false: the player had quit)
    std::vector<std::string> relaunch_args;
};
std::string WriteUpdateJob(const UpdateJob &job);
std::optional<UpdateJob> ReadUpdateJob(std::string_view json, std::string *error);

} // namespace infinity::core::update
