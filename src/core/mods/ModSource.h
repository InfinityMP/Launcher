#pragma once

#include <cstdint>
#include <string>
#include <vector>

// A site the player finds mods on (GameBanana): its lists, a mod's page and its files. Asked on the window's thread,
// answered later: every call returns at once, and what has come is read back by snapshot.
namespace infinity::core::mods {

enum class ModSort { Popular, Newest, Liked };

struct ModQuery {
    int game = 0;                  // the site's id of the game
    std::string search;            // "" the whole list, in `sort`'s order
    ModSort sort = ModSort::Popular;
    int page = 1;
    bool operator==(const ModQuery &) const = default;
};

struct ModCard {
    int id = 0;
    std::string name, author, category;
    std::string thumb;             // a small picture's address ("" none)
    std::string url;               // its page on the site
    int likes = 0, views = 0;
    bool mature = false;           // the site marks it (content ratings): its pictures stay hidden unless asked for
};

struct ModList {
    enum class State { Idle, Loading, Ready, Failed };
    State state = State::Idle;
    ModQuery query;
    std::vector<ModCard> cards;
    int total = 0;                 // every match of the query
    int per_page = 20;
    std::string error;
    int Pages() const { return total > 0 ? (total + per_page - 1) / per_page : 1; }
};

struct ModFile {
    int id = 0;
    std::string name, description;
    uint64_t size = 0;
    std::string md5;               // lower-case hex ("" none given)
    std::string url;               // where it is downloaded from
    bool clean = false;            // the site's virus scan passed it: only these are installed
    int downloads = 0;
};

struct ModDetail {
    enum class State { None, Loading, Ready, Failed };
    State state = State::None;
    int id = 0;
    std::string name, author, version, license, category, url;
    std::string text;              // the description, plain text
    int likes = 0, downloads = 0, views = 0;
    bool mature = false;
    std::vector<std::string> shots; // screenshots, about 530 wide
    std::vector<ModFile> files;
    std::string error;             // "net", "other-game", "not-found"
};

class IModSource {
  public:
    virtual ~IModSource() = default;
    // A list or a search (a later one replaces it).
    virtual void List(const ModQuery &query) = 0;
    virtual ModList Listing() const = 0;
    // A mod's page: asked for once, kept for the next times.
    virtual void Open(int game, int mod) = 0;
    virtual ModDetail Detail(int mod) const = 0;
    // The site's own page of a game's mods, for the browser.
    virtual std::string GamePage(int game) const = 0;
};

} // namespace infinity::core::mods
