#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/games/GameDescriptor.h"
#include "core/games/InstallInspector.h"
#include "core/mods/ModOrigin.h"

namespace infinity::core::mods {

// A recomp's list of the mods it loads, in the file it reads (games::ModListStyle says how it is written). Every change
// rewrites only what it must: the file's other lines, its comments and its order stay.
class IModList {
  public:
    virtual ~IModList() = default;
    // The folders it loads, in its order; nullopt: every folder loads (no list yet, or one that means all).
    virtual std::optional<std::vector<std::string>> Enabled() const = 0;
    // Mods on or off, in one write. installed: every mod's folder, in the order the recomp loads them without a list:
    // what a list made where every folder loaded names. A mod switched on that was already on keeps its place; one
    // that was off goes last (the last one wins a file two mods change). false on a disk error.
    virtual bool SetMany(const std::vector<std::string> &folders, bool on, const std::vector<std::string> &installed) const = 0;
    // One mod on or off.
    bool Set(const std::string &folder, bool on, const std::vector<std::string> &installed) const { return SetMany({folder}, on, installed); }
    // A removed mod taken off the list. false on a disk error.
    virtual bool Forget(const std::string &folder) const = 0;
    // A mod that was just put in its folder: on. A list that keeps origins has it with this one (null: none is known), and
    // nothing of a mod that was there before.
    virtual bool Add(const std::string &folder, const ModOrigin *, const std::vector<std::string> &installed) const { return Set(folder, true, installed); }
    virtual bool KeepsOrigins() const { return false; }
    virtual std::map<std::string, ModOrigin> Origins() const { return {}; } // by folder
};

// The list in file (spec.file is a description's placeholders; file is where it is). Null when there is no file.
// copy: where its second copy is (spec.copy).
std::unique_ptr<IModList> MakeModList(const games::ModListFile &spec, const std::filesystem::path &file, const std::filesystem::path &copy = {});

// A place the description of an install's mods names, {mods} the mods folder ("" for "").
std::filesystem::path ModsPlace(const games::InstallFacts &facts, const std::string &place);

// Where an install's list of mods is ("" the game has none): the "list" file's placeholders, {mods} the mods folder
// (the player's own too).
std::filesystem::path ModListPath(const games::InstallFacts &facts);

// The names in a list as the recomps read it: comma-separated, spaces around each one dropped, each once.
std::vector<std::string> SplitModList(std::string_view text);

} // namespace infinity::core::mods
