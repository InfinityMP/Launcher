#include "core/games/PlayerFiles.h"

#include <algorithm>
#include <chrono>
#include <string>
#include <string_view>
#include <system_error>

#include "core/platform/Paths.h"
#include "core/system/FileTree.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
namespace platform = core::platform;
using system::PathWithin;

namespace {
// * any run of characters, ? one (ASCII letter case aside on Windows).
bool Matches(std::string_view name, std::string_view pattern) {
    auto same = [](char a, char b) {
#if defined(_WIN32)
        auto lower = [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c - 'A' + 'a') : c; };
        return lower(a) == lower(b);
#else
        return a == b;
#endif
    };
    size_t n = 0, p = 0, star = std::string_view::npos, mark = 0;
    while (n < name.size()) {
        if (p < pattern.size() && (pattern[p] == '?' || same(pattern[p], name[n]))) ++n, ++p;
        else if (p < pattern.size() && pattern[p] == '*') star = p++, mark = n;
        else if (star != std::string_view::npos) p = star + 1, n = ++mark;
        else return false;
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

bool Wild(const std::string &s) { return s.find_first_of("*?") != std::string::npos; }

// The paths a pattern names that are there: each name with * or ? matched against its folder's.
std::vector<fs::path> Glob(const fs::path &pattern) {
    std::error_code ec;
    if (!Wild(platform::ToUtf8(pattern))) {
        if (fs::exists(pattern, ec)) return {pattern};
        return {};
    }
    std::vector<fs::path> at = {pattern.root_path()};
    for (const fs::path &part : pattern.relative_path()) {
        const std::string name = platform::ToUtf8(part);
        if (name.empty()) continue;
        std::vector<fs::path> next;
        for (const fs::path &dir : at) {
            if (!Wild(name)) {
                if (fs::exists(dir / part, ec)) next.push_back(dir / part);
                continue;
            }
            for (fs::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec))
                if (Matches(platform::ToUtf8(it->path().filename()), name)) next.push_back(it->path());
        }
        at = std::move(next);
    }
    std::sort(at.begin(), at.end());
    return at;
}

void AddOnce(std::vector<fs::path> &list, const fs::path &p) {
    if (!p.empty() && std::none_of(list.begin(), list.end(), [&](const fs::path &q) { return system::SamePath(p, q); })) list.push_back(p);
}

// The path a text names; nothing when this computer or this install has no value for a placeholder in it.
fs::path Known(const Placeholders &places, const std::string &text) {
    if (text.starts_with('{')) {
        const std::string head = text.substr(0, text.find('}') + 1);
        const std::string value = places.Expand(head);
        if (value.empty() || value == head) return {};
    }
    const fs::path path = places.Path(text);
    return platform::ToUtf8(path).find('{') == std::string::npos ? path : fs::path();
}

// The same install with its {data} in another folder.
Placeholders PlacesWith(const InstallFacts &facts, const fs::path &data) {
    InstallFacts at = facts;
    at.paths.data = data;
    return at.Places();
}

// The saves there are when {data} is this folder.
std::vector<fs::path> SavesIn(const InstallFacts &facts, const fs::path &data) {
    // the install's own manifest may name none, or be older than the place the saves are in now
    std::vector<std::string> texts = facts.Manifest().saves;
    for (const std::string &ours : facts.game->manifest.saves)
        if (std::find(texts.begin(), texts.end(), ours) == texts.end()) texts.push_back(ours);
    const Placeholders places = PlacesWith(facts, data);
    std::vector<fs::path> out;
    for (const std::string &text : texts)
        if (const fs::path pattern = Known(places, text); !pattern.empty())
            for (const fs::path &p : Glob(pattern)) AddOnce(out, p);
    return out;
}

// A setup left its files in this folder.
bool SetUpIn(const InstallFacts &facts, const fs::path &data) {
    const auto &prepare = facts.Manifest().prepare;
    if (!prepare) return false;
    const Placeholders places = PlacesWith(facts, data);
    return std::any_of(prepare->done.begin(), prepare->done.end(), [&](const std::string &file) {
        std::error_code ec;
        return file.starts_with("{data}") && fs::exists(places.Path(file), ec);
    });
}

bool HoldsFiles(const fs::path &path) {
    std::error_code ec;
    if (!fs::is_directory(path, ec)) return fs::exists(path, ec);
    for (fs::recursive_directory_iterator it(path, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
        if (!it->is_directory(ec)) return true;
    return false;
}

long long Seconds(const fs::path &file) {
    std::error_code ec;
    const auto t = fs::last_write_time(file, ec);
    if (ec) return 0;
    const auto age = fs::file_time_type::clock::now() - t; // the file clock's own start differs by system
    return std::chrono::duration_cast<std::chrono::seconds>((std::chrono::system_clock::now() - age).time_since_epoch()).count();
}

long long LastChanged(const std::vector<fs::path> &saves) {
    long long last = 0;
    std::error_code ec;
    for (const fs::path &p : saves) {
        if (!fs::is_directory(p, ec)) last = std::max(last, Seconds(p));
        else
            for (fs::recursive_directory_iterator it(p, fs::directory_options::skip_permission_denied, ec), end; !ec && it != end; it.increment(ec))
                if (!it->is_directory(ec)) last = std::max(last, Seconds(it->path()));
    }
    return last;
}
} // namespace

std::vector<fs::path> DataFolders(const InstallFacts &facts) {
    std::vector<fs::path> out;
    if (!facts.game) return out;
    const Placeholders places = facts.Places();
    AddOnce(out, places.Data());
    AddOnce(out, facts.recorded_data);
    AddOnce(out, facts.install / "recompdata");
    for (const std::string &text : facts.game->infinity.data_places) AddOnce(out, Known(places, text));
    return out;
}

void FindData(InstallFacts &facts) {
    facts.found_data.clear();
    facts.saves_places.clear();
    if (!facts.game) return;
    const Placeholders places = facts.Places();
    for (const std::string &text : facts.game->infinity.data_places)
        if (facts.recorded_data.empty() && (text.starts_with("{ini:") || text.starts_with("{json:"))) facts.recorded_data = Known(places, text);
    if (!facts.paths.data.empty() || !facts.recorded_data.empty() || facts.game->infinity.data_places.empty()) return;

    std::vector<SavesPlace> saved;
    fs::path built;
    for (const fs::path &data : DataFolders(facts)) {
        const std::vector<fs::path> saves = SavesIn(facts, data);
        if (std::any_of(saves.begin(), saves.end(), HoldsFiles)) saved.push_back({data, 0});
        else if (built.empty() && SetUpIn(facts, data)) built = data;
    }
    if (saved.empty()) {
        facts.found_data = built;
        return;
    }
    if (saved.size() > 1) {
        for (SavesPlace &s : saved) s.last_used = LastChanged(SavesIn(facts, s.data));
        std::stable_sort(saved.begin(), saved.end(), [](const SavesPlace &a, const SavesPlace &b) { return a.last_used > b.last_used; });
        facts.saves_places = saved;
    }
    facts.found_data = saved.front().data;
}

fs::path MissingData(const InstallFacts &facts) {
    std::error_code ec;
    if (!facts.game || !facts.game->UsesData()) return {}; // it keeps nothing there, whatever was recorded for it
    // one the player chose was there when they did; a recorded one may only be waiting for the first start
    if (!facts.paths.data.empty()) return fs::is_directory(facts.paths.data, ec) ? fs::path() : facts.paths.data;
    const fs::path &recorded = facts.recorded_data;
    if (recorded.empty() || fs::is_directory(recorded, ec) || fs::is_directory(recorded.parent_path(), ec)) return {};
    return recorded;
}

std::vector<fs::path> FindSaves(const InstallFacts &facts) {
    std::vector<fs::path> out;
    for (const fs::path &data : DataFolders(facts))
        for (const fs::path &p : SavesIn(facts, data)) AddOnce(out, p);
    return out;
}

std::vector<fs::path> FindSettings(const InstallFacts &facts) {
    std::vector<fs::path> out;
    for (const fs::path &data : DataFolders(facts)) {
        const Placeholders places = PlacesWith(facts, data);
        for (const RecompManifest *manifest : {&facts.Manifest(), &facts.game->manifest})
            for (const ManifestConfig &config : manifest->config)
                for (const std::string &file : config.files)
                    if (const fs::path pattern = Known(places, file); !pattern.empty())
                        for (const fs::path &p : Glob(pattern)) AddOnce(out, p);
    }
    return out;
}

std::vector<fs::path> PlayerFiles(const InstallFacts &facts) {
    std::vector<fs::path> out = FindSaves(facts);
    if (!facts.game) return out;
    const Placeholders places = facts.Places();
    for (const RecompManifest *manifest : {&facts.Manifest(), &facts.game->manifest})
        for (const ManifestConfig &config : manifest->config)
            for (const std::string &file : config.files) AddOnce(out, Known(places, file));
    // a data folder that is the install itself holds the program too: what is the player's in it is named above
    for (const fs::path &data : DataFolders(facts))
        if (!PathWithin(facts.install, data)) AddOnce(out, data);
    return out;
}

} // namespace infinity::core::games