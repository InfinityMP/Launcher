#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "core/games/Placeholders.h"
#include "core/games/RecompManifest.h"

namespace infinity::core::games {

// A game on Home: where it is and how it got there. The folder's files are the truth (InspectInstall reads them
// again before each use); this only remembers what the files cannot say.
struct LibraryEntry {
    enum class Origin { Infinity, RecompLauncher, Folder };
    std::string game_id;                  // "mkw"
    std::filesystem::path install;        // {install}
    Origin origin = Origin::Infinity;
    std::filesystem::path copy;           // the player's copy the setup used ("" not known)
    InputPaths inputs;                    // the other files that setup was given, by input id (its NSPs, the keys' file)
    std::vector<std::string> declined;    // the files (SHA-256) of a community mod the player said no to: they do not come by themselves
    std::map<std::string, std::string> accepted; // the setup's licenses the player accepted: the option's id, the license's address
    std::map<std::string, bool> extras;   // the setup's optional parts the player turned on or off, by the option's id
    std::string package;                  // the asset Infinity installed ("" not ours)
    std::string package_sha256;           // its SHA-256 ("" not ours, or installed before it was kept)
    std::string package_version;          // its release's version ("0.1.26"; "" not ours, or installed before it was kept)
    std::string runner;                   // RunnerInfo::id chosen for it ("" the best there is)
    bool in_place = false;                // the setup reads the copy where it is (it must stay there)
    bool held = false;                    // the player chose the recomp's version: no automatic update until they take the latest
    std::string mod_held;                 // the online mod's version the player chose, while it is the one installed ("" none)
    // Another author's online mod: the last approved file a setup here was given, and its version. The mod's folder says it too,
    // but a mod could write there; and nothing older is taken after it.
    // The version alone: the game was in another folder then, and is held to that version all the same.
    std::string mod_sha256, mod_version;
    // The app those two are about ("": from before a game had more than one mod), and the same of the others it was played with.
    struct TakenMod {
        std::string sha256, version;
    };
    std::string mod_app;
    std::map<std::string, TakenMod> other_mods;
    TakenMod Taken(const std::string &app) const;
    void Take(const std::string &app, TakenMod mod);
    bool rebuild = false;                 // its setup runs again: an update's did not go through, or its code has another online mod's in it
    std::string built;                    // the package (SHA-256) a setup last went through with ("" none since this is kept)
    std::string recomp;                   // the recomp that is installed (ModOption::recomp; "" not known yet)
    // Another install of a game on Home, of another recomp of it: the app it was last played with ("": the game's own entry). It
    // comes back when the player chooses one of its apps again.
    std::string aside;
    bool gone = false;                    // the player removed the game: kept for those two alone, and in no list
    bool pre_releases = false;            // the online mod's pre-releases are offered too
    bool hidden = false;                  // a Recomp Launcher install the player took off Home: not listed again
    RecompPaths paths;                    // the parts the player keeps elsewhere (empty: the recomp's own places)
};

// The app each game is played with, by game id: the one of its recomps and mods the player chose, or the one it was set up with.
using GameApps = std::map<std::string, std::string, std::less<>>;

// The community mods the player agreed to, by app id, each with the developer it was from then: another one's is asked about again.
using AgreedApps = std::map<std::string, std::string, std::less<>>;

std::string_view OriginName(LibraryEntry::Origin o); // "infinity", "recomplauncher", "folder"

// Where the entries are kept.
class ILibraryStore {
  public:
    virtual ~ILibraryStore() = default;
    virtual std::vector<LibraryEntry> Load() = 0;
    virtual bool Save(const std::vector<LibraryEntry> &entries) = 0;
    // The library's folder: where new games go ("": the default). Load reads it; Save keeps it.
    virtual std::filesystem::path Folder() const { return {}; }
    virtual bool SaveFolder(const std::filesystem::path & /*folder*/) { return false; }
    // Load reads them; Save keeps them.
    virtual GameApps Apps() const { return {}; }
    virtual bool SaveApps(const GameApps & /*apps*/) { return false; }
    virtual AgreedApps Agreed() const { return {}; }
    virtual bool SaveAgreed(const AgreedApps & /*agreed*/) { return false; }
};

// <launcher data>/library.json, written atomically.
class JsonLibraryStore final : public ILibraryStore {
  public:
    explicit JsonLibraryStore(std::filesystem::path file);
    std::vector<LibraryEntry> Load() override;
    bool Save(const std::vector<LibraryEntry> &entries) override;
    std::filesystem::path Folder() const override { return folder_; }
    bool SaveFolder(const std::filesystem::path &folder) override;
    GameApps Apps() const override { return apps_; }
    bool SaveApps(const GameApps &apps) override;
    AgreedApps Agreed() const override { return agreed_; }
    bool SaveAgreed(const AgreedApps &agreed) override;

  private:
    void ReadRest(std::string_view json); // what is beside the entries

    std::filesystem::path file_;
    std::filesystem::path folder_;
    GameApps apps_;
    AgreedApps agreed_;
};

// The text of a library file, and back (tested apart from the disk).
std::string WriteLibraryJson(const std::vector<LibraryEntry> &entries, const std::filesystem::path &folder = {}, const GameApps &apps = {},
                             const AgreedApps &agreed = {});
std::vector<LibraryEntry> ReadLibraryJson(std::string_view json);
std::filesystem::path ReadLibraryFolder(std::string_view json); // its "folder" ("": the default)
GameApps ReadLibraryApps(std::string_view json);                // its "apps"
AgreedApps ReadLibraryAgreed(std::string_view json);            // its "community_apps"

} // namespace infinity::core::games
