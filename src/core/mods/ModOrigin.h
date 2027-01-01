#pragma once

#include <cstdint>
#include <string>

namespace infinity::core::mods {

// Where a mod came from, when it came from a mod site: kept in the game's list of mods when that has a place for it, else in
// the mod's folder as .gamebanana/info.json, the file
// mkw-recomp's own Mods page reads (a dot folder: no recomp loads anything from it).
struct ModOrigin {
    int id = 0;                          // the mod's id on the site
    std::string name, author, version, category, license, url, text;
    int file_id = 0;
    std::string file_name;
    uint64_t file_size = 0;
    int likes = -1, downloads = -1, views = -1;
    std::string thumb_url;               // its first picture, on the site
    int64_t installed = 0;               // when (seconds since 1970)
};

} // namespace infinity::core::mods
