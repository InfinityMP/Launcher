#pragma once

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/mods/ModList.h"

namespace infinity::core::mods {

// Where a mod came from, when it came from a mod site: kept in its folder as .gamebanana/info.json, the file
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

// The text of info.json, and back. Read: nullopt when it is not such a file.
std::string WriteOrigin(const ModOrigin &origin);
std::optional<ModOrigin> ReadOrigin(std::string_view json);

struct InstalledMod {
    std::string folder;                  // its folder's name: what the recomp's list of enabled mods names
    std::string name;                    // its mod.json's name or title, the site's name, else the folder's
    std::string version, author, description;
    bool enabled = false;                // the recomp loads it
    bool ours = false;                   // Infinity's online mod: always loaded, never turned off or removed here
    std::vector<std::string> parts;      // the markers it has ("romfs", "plugin")
    std::optional<ModOrigin> origin;
};

// Where a game keeps its mods and how it is told which to load.
struct ModStoreSpec {
    std::filesystem::path mods_dir;      // a folder per mod
    std::filesystem::path list_file;     // the file that lists the enabled mods ("" : every folder loads)
    games::ModListFile list;             // how it lists them (where: list_file)
    std::vector<std::string> markers;
    std::string ours_id, ours_name;      // Infinity's online mod's folder and name ("" none)
};

// A game's installed mods. Changes are made at once on disk; nothing here runs while the game plays (the page says so).
class IModStore {
  public:
    virtual ~IModStore() = default;
    virtual const std::filesystem::path &Folder() const = 0;
    // The mods, ours first, then by name.
    virtual std::vector<InstalledMod> List() const = 0;
    // The recomp keeps a list of the mods it loads: one can be off without being removed.
    virtual bool CanSwitch() const = 0;
    // false with error: "ours", "unknown", "write".
    virtual bool SetEnabled(const std::string &folder, bool on, std::string *error) = 0;
    // Every mod but ours on or off, in one change of the list. false with error: "unknown" (no list), "write".
    virtual bool SetAllEnabled(bool on, std::string *error) = 0;
    // Its folder deleted and its name taken off the list. false with error: "ours", "unknown", "delete".
    virtual bool Remove(const std::string &folder, std::string *error) = 0;
};

// The store over a mods folder and the recomp's list of the ones it loads (ModList: an ini's "mods = a, b" as
// mkw-recomp, mtf-recompiled and SpaceAnimalsRecomp read theirs, a TOML value, a line per mod).
class FolderModStore final : public IModStore {
  public:
    explicit FolderModStore(ModStoreSpec spec);

    const std::filesystem::path &Folder() const override { return spec_.mods_dir; }
    std::vector<InstalledMod> List() const override;
    bool CanSwitch() const override { return list_ != nullptr; }
    bool SetEnabled(const std::string &folder, bool on, std::string *error) override;
    bool SetAllEnabled(bool on, std::string *error) override;
    bool Remove(const std::string &folder, std::string *error) override;

  private:
    std::vector<std::string> Folders() const; // the mods' folders, by name: the order a recomp loads them without a list
    bool Known(const std::string &folder) const;

    ModStoreSpec spec_;
    std::shared_ptr<const IModList> list_;
};

} // namespace infinity::core::mods
