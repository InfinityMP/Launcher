#pragma once

#include <filesystem>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

// Removing and updating folders that also hold files of the player's: what must stay is named, and nothing is ever
// reached through a link.
namespace infinity::core::system {

// path is folder or inside it (lexically, letter case aside on Windows).
bool PathWithin(const std::filesystem::path &path, const std::filesystem::path &folder);
// The same path, written differently or not.
bool SamePath(const std::filesystem::path &a, const std::filesystem::path &b);

// path is itself a link to somewhere else: a symbolic link, or a Windows junction (which std::filesystem takes for a
// folder, so that removing it would empty the folder it leads to).
bool IsLink(const std::filesystem::path &path);

using TreeFailures = std::vector<std::pair<std::filesystem::path, std::error_code>>;

// Removes path and everything in it but what keep names (and the folders on the way to those). A link is removed,
// never what it leads to; one that leads to something kept stays. Read-only files go too. What could not be removed is
// added to failed, the rest still tried.
void RemoveTree(const std::filesystem::path &path, const std::vector<std::filesystem::path> &keep, TreeFailures &failed);

// Moves what is in from into to, as unpacking an archive there would: a file takes the place of the one of its name,
// and everything else in to stays. A file there that keep names, or that is in a folder it names, stays as it is.
bool MergeTree(const std::filesystem::path &from, const std::filesystem::path &to, const std::vector<std::filesystem::path> &keep,
               std::string *error);

} // namespace infinity::core::system
