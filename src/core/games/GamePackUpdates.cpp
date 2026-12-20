#include "core/games/GamePackUpdates.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/system/Archive.h"
#include "core/update/Releases.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

constexpr auto kEvery = std::chrono::hours(1);

std::optional<PackIndex> ReadIndexFile(const fs::path &file, std::string *error) {
    std::ifstream in(file, std::ios::binary);
    std::ostringstream text;
    if (in) text << in.rdbuf();
    return ParsePackIndex(text.str(), error);
}

} // namespace

GamePackUpdater::GamePackUpdater(system::IDownloader &downloader, std::string url, fs::path data_dir, int64_t in_use, std::string launcher_version,
                                 std::vector<std::string> offered)
    : downloader_(downloader), url_(std::move(url)), data_dir_(std::move(data_dir)), in_use_(in_use), version_(std::move(launcher_version)),
      offered_(std::move(offered)) {}

GamePackUpdater::~GamePackUpdater() {
    {
        const std::lock_guard lock(mutex_);
        stop_ = true;
    }
    cancel_ = true;
    wake_.notify_all();
    if (worker_.joinable()) worker_.join();
}

void GamePackUpdater::Start() {
    worker_ = std::thread([this] {
        for (;;) {
            Check();
            std::unique_lock lock(mutex_);
            if (wake_.wait_for(lock, kEvery, [this] { return stop_; })) return;
        }
    });
}

GamePackNews GamePackUpdater::News() const {
    const std::lock_guard lock(mutex_);
    return news_;
}

void GamePackUpdater::Told() {
    const std::lock_guard lock(mutex_);
    news_.ready = false;
}

bool GamePackUpdater::Fetch(const std::string &url, const fs::path &file, uint64_t size, const std::string &sha256) {
    system::DownloadRequest get;
    get.url = url, get.destination = file, get.expected_size = size, get.expected_sha256 = sha256;
    const auto got = downloader_.Download(get, [](const system::DownloadProgress &) {}, cancel_);
    if (!got.Ok() && !cancel_) log::Info("game library: {} not downloaded: {}", url, got.error);
    return got.Ok();
}

bool GamePackUpdater::Check() {
    const fs::path downloads = data_dir_ / "downloads" / "game-library", now = PackFolder(data_dir_), next = NextPackFolder(data_dir_);
    std::error_code ec;
    fs::create_directories(downloads, ec);
    const fs::path index_file = downloads / "library.json";
    fs::remove(index_file, ec);
    fs::remove(fs::path(index_file.native() + fs::path(".part").native()), ec); // never resumed: it may be another by now
    if (!Fetch(url_, index_file, 0, "")) return false;
    std::string error;
    auto published = ReadIndexFile(index_file, &error);
    fs::remove(index_file, ec);
    if (!published) {
        log::Warning("game library: the published {}", error);
        return false;
    }
    if (published->revision < in_use_ || published->revision <= waiting_) return false; // this launcher came with a newer one, or it waits
    const auto have = fs::exists(now / "library.json", ec) ? ReadIndexFile(now / "library.json", nullptr) : std::nullopt;
    // the same one: only a game an older launcher could not take may be left to get
    const bool same = published->revision == in_use_;
    if (same && (!have || have->revision != in_use_)) return false;

    fs::remove_all(next, ec);
    fs::create_directories(next, ec);
    std::vector<std::string> changed, playable;
    bool took = false; // a game of it came (one coming soon too)
    for (PackIndex::Entry &e : published->games) {
        const PackIndex::Entry *old = have ? have->Find(e.id) : nullptr;
        auto keep_old = [&] {
            std::error_code copying;
            if (fs::exists(now / e.id, copying)) fs::copy(now / e.id, next / e.id, fs::copy_options::recursive, copying);
            return !copying;
        };
        if (old && !e.sha256.empty() && old->sha256 == e.sha256) {
            if (!keep_old()) return false;
            continue;
        }
        if (!e.min_launcher.empty() && update::CompareVersions(version_, e.min_launcher) < 0) {
            log::Info("game library: {} needs launcher {}; it stays as it is", e.id, e.min_launcher);
            if (!keep_old()) return false;
            e.sha256 = old ? old->sha256 : ""; // what is there: taken once the launcher is new enough
            continue;
        }
        if (e.sha256.empty()) return false; // never unchecked
        const fs::path zip = downloads / (e.id + "-" + e.sha256.substr(0, 12) + ".zip");
        if (!Fetch(e.url, zip, e.size, e.sha256)) return false;
        const auto unpacked = system::ExtractArchive(zip, next / e.id, "", [](uint64_t) {}, cancel_);
        fs::remove(zip, ec);
        if (cancel_) return false;
        PackSet read;
        if (!unpacked.ok || !read.Read(next, e.id, &error)) { // as it is until a later revision mends it
            log::Warning("game library: {}", unpacked.ok ? error : e.id + ": " + unpacked.error);
            fs::remove_all(next / e.id, ec);
            if (!keep_old()) return false;
            continue;
        }
        took = true;
        if (const BuiltInCatalog game(read.Files(), BuiltInCatalog::Pick::Playable); !game.All().empty()) { // not one coming soon
            changed.push_back(game.All().front().Name());
            if (std::find(offered_.begin(), offered_.end(), e.id) == offered_.end()) playable.push_back(e.id);
        }
    }
    if (same && changed.empty()) {
        fs::remove_all(next, ec);
        return false;
    }
    { // written last: the library is whole
        std::ofstream out(next / "library.json", std::ios::binary | std::ios::trunc);
        out << WritePackIndex(*published);
        if (!out.flush()) return false;
    }
    log::Info("game library: revision {} is here for the next start ({} changed)", published->revision, changed.size());
    const std::lock_guard lock(mutex_);
    waiting_ = published->revision;
    news_.ready = took; // only games that stayed as they were (broken, for a newer launcher): it waits for the next start
    news_.games = std::move(changed);
    news_.playable = std::move(playable);
    return true;
}

} // namespace infinity::core::games
