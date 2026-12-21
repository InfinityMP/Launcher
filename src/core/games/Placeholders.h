#pragma once

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace infinity::core::games {

// The parts of a recomp the player keeps elsewhere (Recomp Launcher can spread one over several folders). An empty
// path: the recomp's own place.
struct RecompPaths {
    std::filesystem::path program; // the program that starts the game, in place of the manifest's start.program
    std::filesystem::path mods;    // the mods folder, in place of the mod's mods_dir
    std::filesystem::path data;    // {data}, in place of {install}/recompdata
    bool operator==(const RecompPaths &) const = default;
};

// Recomp Launcher's placeholders, for one install: {install}, {data} = {install}/recompdata (or the player's own),
// {input:<id>}, the read-only {documents} {local} {config} {appdata} {home}, and {json:<file>:<key>}: the text <key> holds in
// the JSON file <file> of {install} (a recomp's own installer may record a folder there), {ini:<file>:<key>} an ini file's.
// Infinity's own: {exe} (".exe" for a Windows build, "" for another) and {lib} (".dll" or ".so"), so one file a mod
// brings for every system names the program of the build installed ("mods/diablo3mp/diablo3mp{exe}").
class Placeholders {
  public:
    explicit Placeholders(const std::filesystem::path &install, const RecompPaths &own = {});

    Placeholders &Input(const std::string &id, const std::filesystem::path &path);
    Placeholders &Set(const std::string &name, const std::string &value); // any other {name}
    // A {name} worked out only when a text has it (it reads a file).
    Placeholders &SetLazy(const std::string &name, std::function<std::string(const Placeholders &)> value);
    // The system folders ({appdata}, {config}, {local}, {documents}, {home}) of a Windows user whose %APPDATA% is this
    // one: a Windows build through Proton or Wine has its own.
    Placeholders &WindowsUser(const std::filesystem::path &appdata);
    // {exe} and {lib} for a build of Windows (true) or of this other system; by default this computer's own.
    Placeholders &BuildFor(bool windows);

    // text with every placeholder it knows replaced; one it does not know stays as written.
    std::string Expand(const std::string &text) const;
    std::vector<std::string> Expand(const std::vector<std::string> &texts) const;
    // a manifest path: expanded, and relative ones taken from {install}.
    std::filesystem::path Path(const std::string &text) const;

    const std::filesystem::path &Install() const { return install_; }
    const std::filesystem::path &Data() const { return data_; }
    // The mods folder: the player's own, else mods_dir (a manifest path).
    std::filesystem::path Mods(const std::string &mods_dir) const;
    // The program that starts the game: the player's own, else the first candidate there is (the first candidate when
    // none is; "" without candidates).
    std::filesystem::path Program(const std::vector<std::string> &candidates) const;

  private:
    std::filesystem::path install_, data_;
    RecompPaths own_;
    std::map<std::string, std::string> values_;
    std::map<std::string, std::function<std::string(const Placeholders &)>> lazy_;
};

} // namespace infinity::core::games
