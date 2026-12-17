#pragma once

#include <chrono>
#include <condition_variable>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>

#include "core/mods/ModSource.h"

// GameBanana (gamebanana.com), through its public API v11: no key, GET only. Learnt from mkw-recomp's Get Mods page
// (tools/mod/gamebanana.py): a game's Mod/Index in an order, Util/Search/Results for a search, a mod's ProfilePage, its
// answers kept 10 minutes and at most 60 asks a minute. Only a file the site's scan calls clean is installed, only from
// gamebanana.com, and its MD5 and size are checked once downloaded.
namespace infinity::core::mods {

// The addresses asked (pure).
std::string GameBananaListUrl(const ModQuery &query, int per_page);
std::string GameBananaProfileUrl(int mod);
std::string GameBananaGameUrl(int game); // the game's page on the site, for the browser
// An address on GameBanana itself (gamebanana.com or one of its hosts), over https.
bool IsGameBananaUrl(std::string_view url);

// The answers read (pure). A list: false when it is not one. A page: false when it is not one, error "other-game"
// when the mod is another game's.
bool ParseGameBananaList(std::string_view json, ModList &out);
bool ParseGameBananaProfile(std::string_view json, int game, ModDetail &out, std::string *error);
// GameBanana's HTML (a description, a license) as plain text: a line a paragraph, a list's items after "• ".
std::string PlainText(std::string_view html, size_t most = 0);
// The license as a short text: a Creative Commons one by its name ("CC BY-NC-ND 4.0"), else its words.
std::string LicenseText(std::string_view html);

// IModSource over GameBanana, on a thread of its own: one ask at a time, a list asked again replacing the one waited for.
class GameBananaSource final : public IModSource {
  public:
    // fetch: an address's body, nullopt when it did not come (the tests' own; default: HttpGetStream).
    using Fetch = std::function<std::optional<std::string>(const std::string &url)>;
    explicit GameBananaSource(Fetch fetch = {});
    ~GameBananaSource() override;
    GameBananaSource(const GameBananaSource &) = delete;
    GameBananaSource &operator=(const GameBananaSource &) = delete;

    void List(const ModQuery &query) override;
    ModList Listing() const override;
    void Open(int game, int mod) override;
    ModDetail Detail(int mod) const override;
    std::string GamePage(int game) const override { return GameBananaGameUrl(game); }

  private:
    struct Ask {
        bool list = true;
        ModQuery query;
        int game = 0, mod = 0;
        uint64_t seq = 0;
    };
    void Work();
    std::optional<std::string> Get(const std::string &url); // the worker's: cached, throttled

    Fetch fetch_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::deque<Ask> asks_;
    uint64_t list_seq_ = 0;
    ModList listing_;
    std::map<int, ModDetail> details_;
    std::map<std::string, std::pair<std::chrono::steady_clock::time_point, std::string>> cache_; // the worker's
    std::deque<std::chrono::steady_clock::time_point> recent_;                                    // the worker's
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::mods
