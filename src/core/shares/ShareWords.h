#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "core/shares/ShareAddress.h"
#include "core/shares/ShareClient.h"

// What Linux's tools say about shares, read (no system call here: the tests read them on any system).
namespace infinity::core::shares {

// cifs / smb3 mounts in a /proc/mounts text ("\040" a space): each share and where it is mounted.
std::vector<std::pair<ShareAddress, std::string>> ParseMounts(std::string_view proc_mounts);
// A folder of GVfs's FUSE dir: "smb-share:domain=X,server=nas,share=games,user=me" -> nas, games.
std::optional<ShareAddress> FromGvfsName(std::string_view name);

// The address kio-fuse's mountUrl takes: the login in it ("domain;user:password@", escaped), as KIO reads it.
std::string KioFuseUrl(const ShareAddress &a, const ShareLogin &login);
// kio-fuse's error (a D-Bus error's text, an errno's words): what it means for this login.
ShareError KioFuseError(std::string_view words, bool guest);
// gdbus call's answer "('/run/user/1000/kio-fuse-AbCdEf/smb/nas/games',)" -> the path; "" for anything else.
std::string GdbusString(std::string_view out);
// gio mount's / gio list's words: what they mean for this login.
ShareError GioError(std::string_view words, bool guest);

} // namespace infinity::core::shares
