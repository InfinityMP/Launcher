#pragma once

#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <thread>
#include <utility>
#include <vector>

// SteamGridDB (steamgriddb.com), the pictures its community makes for games, through its public API v2: a game by its name,
// then its covers, squares, backgrounds and logos. It is only ever read (GET). The API wants a key: the launcher's own, given to
// the build and never in the repository; without one there is nothing to ask. All players share that key: answers are kept 10
// minutes, asks are few a minute, and the site saying "too many" is told as such.
// Left out: pictures marked adult, as a joke or for flashing, those too large to show, and any that is neither PNG nor JPEG.
namespace infinity::core::games {

enum class ArtPart { Cover, Square, Hero, Logo };
inline constexpr ArtPart kArtParts[] = {ArtPart::Cover, ArtPart::Square, ArtPart::Hero, ArtPart::Logo};
const char *ArtPartName(ArtPart part); // "cover", "square", "hero", "logo": as a game pack names them

struct ArtGame {
    int id = 0;
    std::string name;
    int year = 0; // 0: not told
};
struct ArtPicture {
    int id = 0;
    std::string url, thumb, author;
    int width = 0, height = 0;
};
enum class ArtState { Idle, Loading, Ready, Failed };
struct ArtGames {
    ArtState state = ArtState::Idle;
    std::string search;          // what was asked
    std::string error;           // Failed: "net", "busy" (too many asks), "key" (the site does not take it)
    std::vector<ArtGame> games;
};
struct ArtPictures {
    ArtState state = ArtState::Idle;
    int game = 0;
    ArtPart part = ArtPart::Cover;
    int page = 0, pages = 1;     // from 0
    std::string error;
    std::vector<ArtPicture> pictures;
};

// The addresses asked, and the answers read (pure). false: it is not one.
std::string SteamGridDbSearchUrl(std::string_view name);
std::string SteamGridDbPicturesUrl(int game, ArtPart part, int page);
bool ParseSteamGridDbGames(std::string_view json, ArtGames &out);
bool ParseSteamGridDbPictures(std::string_view json, ArtPictures &out);
// A PNG or JPEG on one of SteamGridDB's own hosts, over https.
bool IsSteamGridDbPicture(std::string_view url);

// Asked on a thread of its own, one ask at a time; one asked again takes the place of the one waited for.
class SteamGridDb {
  public:
    struct Answer {
        int status = 0; // 0: none came
        std::string body;
    };
    using Fetch = std::function<Answer(const std::string &url)>;
    // fetch: the tests' own; default: the site's, asked with the key.
    explicit SteamGridDb(std::string key, Fetch fetch = {});
    ~SteamGridDb();
    SteamGridDb(const SteamGridDb &) = delete;
    SteamGridDb &operator=(const SteamGridDb &) = delete;

    bool Available() const { return available_; } // there is a key
    void Search(const std::string &name);
    ArtGames Found() const;
    void Look(int game, ArtPart part, int page);
    ArtPictures Pictures() const;

  private:
    using Clock = std::chrono::steady_clock;
    void Work();
    Answer Get(const std::string &url); // the worker's: kept, and not too often

    const bool available_;
    const Fetch fetch_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::optional<std::string> search_;    // asked, not begun
    std::optional<ArtPictures> look_;
    uint64_t search_seq_ = 0, look_seq_ = 0; // of the last one asked
    ArtGames found_;
    ArtPictures pictures_;
    std::map<std::string, std::pair<Clock::time_point, std::string>> cache_; // the worker's
    std::deque<Clock::time_point> recent_;                                    // the worker's
    bool stop_ = false;
    std::thread worker_;
};

} // namespace infinity::core::games
