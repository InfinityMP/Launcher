#include "core/games/PlayerFiles.h"

#include <algorithm>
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

bool Same(const fs::path &a, const fs::path &b) { return PathWithin(a, b) && PathWithin(b, a); }

void AddOnce(std::vector<fs::path> &list, const fs::path &p) {
    if (!p.empty() && std::none_of(list.begin(), list.end(), [&](const fs::path &q) { return Same(p, q); })) list.push_back(p);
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

} // namespace

std::vector<fs::path> DataFolders(const InstallFacts &facts) {
    std::vector<fs::path> out;
    if (!facts.game) return out;
    const Placeholders places = facts.Places();
    AddOnce(out, places.Data());
    AddOnce(out, facts.layout_data);
    AddOnce(out, facts.install / "recompdata");
    for (const std::string &text : facts.game->infinity.data_places) AddOnce(out, Known(places, text));
    return out;
}

std::vector<fs::path> FindSaves(const InstallFacts &facts) {
    std::vector<fs::path> out;
    if (!facts.game) return out;
    // the install's own manifest may name none, or be older than the place the saves are in now
    std::vector<std::string> texts = facts.Manifest().saves;
    for (const std::string &ours : facts.game->manifest.saves)
        if (std::find(texts.begin(), texts.end(), ours) == texts.end()) texts.push_back(ours);
    InstallFacts at = facts;
    for (const fs::path &data : DataFolders(facts)) {
        at.paths.data = data;
        const Placeholders places = at.Places();
        for (const std::string &text : texts) {
            const fs::path pattern = Known(places, text);
            if (pattern.empty()) continue;
            for (const fs::path &p : Glob(pattern)) AddOnce(out, p);
        }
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