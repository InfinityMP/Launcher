#pragma once

#include <filesystem>
#include <vector>

#include "core/games/InstallInspector.h"

// What in an install is the player's: no uninstall or update may take it without being told to.
namespace infinity::core::games {

// Every folder {data} can be for this install, the one in use first: the player's own or the layout's,
// {install}/recompdata, and those the game's profile names (InfinityProfile::data_places). They need not be there.
std::vector<std::filesystem::path> DataFolders(const InstallFacts &facts);

// Works out facts.recorded_data, found_data and saves_places for an install whose {data} the player did not choose.
void FindData(InstallFacts &facts);

// The player's data folder when it is not there (its disk is not connected, it was moved): the game must not start on
// an empty one made in its place. Empty when all is well.
std::filesystem::path MissingData(const InstallFacts &facts);

// The saves the recomp's manifest names, or ours for it (their "saves"; * and ? in a name match files), in every one of
// DataFolders: those there now.
std::vector<std::filesystem::path> FindSaves(const InstallFacts &facts);

// The recomp's settings files, by its manifest or ours for it, in every one of DataFolders: those there now. A manifest may
// name one of them among its saves too.
std::vector<std::filesystem::path> FindSettings(const InstallFacts &facts);

// What unpacking a package over the install leaves as it is: the saves, the recomp's settings files and its data folder.
std::vector<std::filesystem::path> PlayerFiles(const InstallFacts &facts);

} // namespace infinity::core::games
