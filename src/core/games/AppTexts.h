#pragma once

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "core/i18n/GameTexts.h"

// An app's words in other languages: one more file of its release, that its infinity.json names with its size and SHA-256
// ("texts"), so the seal covers it too. {"pt-BR": {"game.about": "...", "resolution": "Resolução"}}: by language, the keys of
// core/games/SettingText.h. They are for show: without them the game has its infinity.json's own words, English.
namespace infinity::core::games {

struct ApprovedFile;
struct ApprovedBuild;
struct LiveLibrary;

// The file a manifest names for them; nothing: none.
std::optional<ApprovedFile> TextsFile(const std::string &manifest);

struct AppTexts {
    std::string sha256;                        // the file they are of
    std::map<std::string, std::string> languages; // as a .lang file has them, by the language's code
};
using AppTextsByApp = std::map<std::string, std::shared_ptr<const AppTexts>, std::less<>>;

// What of that file can be shown: a language or a text that is not as it should be is left out. wrong: the first of those, in
// words for its developer ("" none).
AppTexts ReadAppTexts(const std::string &json, std::string *wrong = nullptr);

// --check-manifest: what is wrong with that file, there beside the infinity.json ("" nothing).
std::string CheckTexts(const ApprovedFile &named, const std::filesystem::path &file);

// The words of the games put together, by game and language: the library's, and those of the app each game is described by.
class GameWords {
  public:
    GameWords(const LiveLibrary &live, const AppTextsByApp &texts);
    std::vector<i18n::GameTextFile> Files() const; // for as long as this lives

  private:
    std::map<std::string, std::map<std::string, std::string>> words_;
};

} // namespace infinity::core::games
