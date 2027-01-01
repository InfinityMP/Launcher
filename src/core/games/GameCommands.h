#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/games/InstallInspector.h"
#include "core/system/Process.h"

namespace infinity::core::games {

// How the launcher starts a recomp's programs, as Recomp Launcher does: the manifest's command, Recomp Launcher's
// environment (RECOMPLAUNCHER=1, RECOMPLAUNCHER_DATA), and what Infinity adds (the mod, INFINITY_LAUNCHER=1).
// Building a command reads which program candidate exists and runs nothing; on Linux it gives a native program
// its execute bit when it lacks one (a downloaded AppImage, a zip made on Windows).

struct LaunchContext {
    bool big_picture = false;           // the Steam Deck, gamescope or the launcher in full screen
    std::string pad;                    // "xbox" | "playstation" | "" unknown
    bool with_mod = true;               // online: the Infinity mod on
    bool front_end = false;             // the recomp's own launcher (the Play caret's "Open <recomp>"), not the game
    std::string room;                   // straight into this player's room, by its code (InfinityProfile::rooms), or on the SDK a place (IsPlace); "" none
    std::map<std::string, std::string> env = {}; // what a game on the SDK is told of the network (GameService sets it)
    enum class Meet { Server, Host, Join } meet = Meet::Server; // Host, Join: without a server, as the game's Connect says
    std::string address = {};           // Join: the host's (ConnectAddress)
};

// What a setup is told besides the files.
struct SetupChoices {
    std::vector<std::string> option_args; // what its options that are on add to its arguments (ManifestOption)
    std::string version;                  // {version}: the recomp's version it sets up ("" not known)
};

// The setup (prepare) of an install. copy: the player's copy ("" when the manifest keeps one: arguments naming it
// are left out); others: the other files the setup asks for (an argument naming an optional one not given is left
// out). nullopt with error set when the manifest has no prepare, its program is missing or a needed file was not given.
// in_place: the game's InPlaceSetup (the copy read where it is) in place of the copy into the install.
std::optional<system::ProcessSpec> BuildPrepareCommand(const InstallFacts &facts, const std::filesystem::path &copy,
                                                       const InputPaths &others, int jobs, bool in_place, std::string *error,
                                                       const SetupChoices &choices = {});

// The game itself.
std::optional<system::ProcessSpec> BuildStartCommand(const InstallFacts &facts, const LaunchContext &context, std::string *error);

// What the player typed as a host's address or code, as it may be given to a game: its spaces gone, letters, digits and . : - _ [ ]
// alone, 100 at most and no option of a program's. "" it is none.
std::string ConnectAddress(std::string_view typed);

// The tasks whose program is there and is one this computer runs by itself, with that program.
struct TaskHere {
    const GameTask *task = nullptr;
    std::filesystem::path program;
};
std::vector<TaskHere> TasksHere(const InstallFacts &facts);
// One of them, as the player chose it (choice: its id, "" for a task without any; file: the one picked).
std::optional<system::ProcessSpec> BuildTaskCommand(const InstallFacts &facts, std::string_view task, std::string_view choice,
                                                    const std::filesystem::path &file, std::string *error);

// Why the player cannot go into a room of this version of the game: "setup", "version", "full"; "" they can.
std::string RoomProblem(const InstallFacts &facts, const std::string &version, bool full);

// What runs before the game each time (Star Fox's shader precompile); nullopt when nothing does.
std::optional<system::ProcessSpec> BuildBeforeStartCommand(const InstallFacts &facts, const LaunchContext &context);

// The message an exit code of the game has in its manifest; "" when it is a normal end or not listed.
std::string ExitMessage(const InstallFacts &facts, int code);
bool IsNormalExit(const InstallFacts &facts, int code);
// The game ended asking to be set up again (its manifest's exit_codes names the code "setup": its built files no longer
// fit its program), which the launcher does with its own progress, from the files it was set up from.
bool WantsSetup(const InstallFacts &facts, int code);

} // namespace infinity::core::games
