#include "core/games/NupLayout.h"

#include <algorithm>
#include <cctype>
#include <format>
#include <set>
#include <system_error>

#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

constexpr uint64_t kUpdateBits = 0xFFF; // a base game and its updates have the same id but for these
constexpr uint64_t kUpdateId = 0x800;   // what an update is published under

struct Given {
    fs::path file;
    std::vector<NupTitle> titles;
    uint64_t bytes = 0;
};

// The game's name, as the file's name begins ("Splatoon Raiders [0400...][v0].nup").
std::string GameName(const fs::path &file, uint64_t id) {
    std::string name = platform::ToUtf8(file.stem());
    name.resize(std::min(name.find('['), name.size()));
    while (name.ends_with(' ')) name.pop_back();
    return name.empty() ? std::format("{:016X}", id) : name;
}

// A name nobody has there yet, nor another file being made.
fs::path NewFile(const fs::path &folder, const std::string &name, uint64_t id, uint32_t version, const NupWork &work) {
    const std::string stem = std::format("{} [{:016X}][v{}]", name, id, version);
    std::error_code ec;
    for (int i = 1;; ++i) {
        const fs::path file = folder / platform::FromUtf8(stem + (i > 1 ? std::format(" ({})", i) : "") + ".nup");
        if (!fs::exists(file, ec) && !work.Makes(file)) return file;
    }
}

} // namespace

bool NupWork::Makes(const fs::path &file) const {
    return std::any_of(outputs.begin(), outputs.end(), [&](const NupOutput &o) { return o.file == file; });
}

bool IsNup(const fs::path &file) {
    std::string ext = platform::ToUtf8(file.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    std::error_code ec;
    return ext == ".nup" && fs::is_regular_file(file, ec);
}

NupLook LookAtNups(const NupCopy &want, const std::vector<fs::path> &files) {
    NupLook look;
    std::vector<Given> given;
    std::vector<NupPick> game; // its titles, the first of each version
    std::error_code ec;
    for (const fs::path &file : files) {
        if (std::any_of(given.begin(), given.end(), [&](const Given &g) { return g.file == file || fs::equivalent(g.file, file, ec); })) continue;
        const auto titles = ListNup(file);
        look.file = file;
        if (!titles) return look.verdict = NupLook::Verdict::Unreadable, look;
        bool ours = false;
        for (const NupTitle &t : *titles) {
            if ((t.id & ~kUpdateBits) != (want.title_id & ~kUpdateBits)) continue;
            ours = true;
            if (std::none_of(game.begin(), game.end(), [&](const NupPick &p) { return p.title.version == t.version; })) game.push_back({file, t});
        }
        if (!ours) return look.verdict = NupLook::Verdict::OtherGame, look;
        given.push_back({file, *titles, fs::file_size(file, ec)});
    }
    look.file.clear();

    // which title each wanted version is: itself, or the newest update nothing else wants
    std::set<uint32_t> wanted, used;
    for (const auto &[input, versions] : want.inputs) wanted.insert(versions.begin(), versions.end());
    std::map<uint32_t, NupPick> picked;
    const auto has = [&](uint32_t version) { return std::find_if(game.begin(), game.end(), [&](const NupPick &p) { return p.title.version == version; }); };
    for (const uint32_t v : wanted)
        if (const auto it = has(v); it != game.end()) picked.emplace(v, *it), used.insert(v);
    if (wanted.contains(0) && !picked.contains(0)) return look.verdict = NupLook::Verdict::NeedsBase, look;
    for (const uint32_t v : wanted) {
        if (picked.contains(v)) continue;
        const NupPick *newest = nullptr;
        for (const NupPick &p : game)
            if (p.title.version && !used.contains(p.title.version) && (!newest || p.title.version > newest->title.version)) newest = &p;
        if (!newest) return look.verdict = NupLook::Verdict::NeedsUpdate, look;
        picked.emplace(v, *newest), used.insert(newest->title.version);
    }

    const auto source = [&](const fs::path &file) -> const Given & {
        return *std::find_if(given.begin(), given.end(), [&](const Given &g) { return g.file == file; });
    };
    for (const auto &[input, versions] : want.inputs) {
        std::vector<NupPick> titles;
        for (const uint32_t v : versions) titles.push_back(picked.at(v));
        // one of the files as it is: with all of them in it or, for one title, with nothing else
        const auto ready = std::find_if(given.begin(), given.end(), [&](const Given &g) {
            return (titles.size() > 1 || g.titles.size() == 1) && std::all_of(titles.begin(), titles.end(), [&](const NupPick &p) {
                return std::any_of(g.titles.begin(), g.titles.end(), [&](const NupTitle &t) { return t.id == p.title.id && t.version == p.title.version; });
            });
        });
        if (ready != given.end()) {
            look.given[input] = ready->file;
            continue;
        }
        const Given &first = source(titles.front().from);
        if (titles.size() > 1) {
            uint32_t newest = 0;
            for (const NupPick &p : titles) newest = std::max(newest, p.title.version);
            const fs::path file = NewFile(first.file.parent_path(), GameName(first.file, titles.front().title.id), titles.front().title.id & ~kUpdateBits, newest, look.work);
            look.given[input] = file;
            look.work.outputs.push_back({file, std::move(titles)});
            continue;
        }

        look.work.splits = true;
        const auto same = [](const NupPick &a, const NupPick &b) { return a.from == b.from && a.title.id == b.title.id && a.title.version == b.title.version; };
        const auto made = [&] {
            return std::find_if(look.work.outputs.begin(), look.work.outputs.end(), [&](const NupOutput &o) { return o.titles.size() == 1 && same(o.titles.front(), titles.front()); });
        };
        if (made() == look.work.outputs.end()) // all it holds, so that nothing is lost with it
            for (const NupTitle &t : first.titles) {
                const uint64_t id = (t.id & ~kUpdateBits) | (t.version ? kUpdateId : 0);
                look.work.outputs.push_back({NewFile(first.file.parent_path(), GameName(first.file, t.id), id, t.version, look.work), {{first.file, t}}});
            }
        look.given[input] = made()->file;
    }
    if (look.work.outputs.empty()) return look;

    look.verdict = NupLook::Verdict::Convert;
    for (const Given &g : given) {
        const auto copied = [&](const NupTitle &t) {
            return std::any_of(look.work.outputs.begin(), look.work.outputs.end(), [&](const NupOutput &o) {
                return std::any_of(o.titles.begin(), o.titles.end(), [&](const NupPick &p) { return p.from == g.file && p.title.id == t.id && p.title.version == t.version; });
            });
        };
        if (std::none_of(g.titles.begin(), g.titles.end(), copied)) continue;
        look.work.bytes += g.bytes;
        const bool still_given = std::any_of(look.given.begin(), look.given.end(), [&](const auto &i) { return i.second == g.file; });
        if (!still_given && std::all_of(g.titles.begin(), g.titles.end(), copied)) look.work.replaced.push_back(g.file);
    }
    return look;
}

} // namespace infinity::core::games
