#include "core/games/GamePacks.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/games/JsonRead.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;

namespace {

constexpr const char *kIndex = "library.json";

std::optional<std::string> ReadBytes(const fs::path &file) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec)) return std::nullopt;
    std::ifstream in(file, std::ios::binary);
    if (!in) return std::nullopt;
    std::ostringstream bytes;
    bytes << in.rdbuf();
    return std::move(bytes).str();
}

std::optional<PackIndex> ReadIndex(const fs::path &folder, std::string *error) {
    const auto text = ReadBytes(folder / kIndex);
    if (!text) {
        if (error) *error = platform::ToUtf8(folder / kIndex) + " is not there";
        return std::nullopt;
    }
    return ParsePackIndex(*text, error);
}

} // namespace

bool ValidPackId(std::string_view id) {
    return !id.empty() && id.size() <= 40 && std::all_of(id.begin(), id.end(), [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '-' || c == '_';
    });
}

std::optional<PackIndex> ParsePackIndex(std::string_view text, std::string *error) {
    auto fail = [&](const std::string &why) {
        if (error) *error = "library.json: " + why;
        return std::nullopt;
    };
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root)) return fail("not a JSON object");
    if (json::U64(root, "format") != 1) return fail("a format this launcher does not know");
    PackIndex index;
    index.revision = static_cast<int64_t>(json::U64(root, "revision"));
    if (index.revision < 1) return fail("no revision");
    yyjson_val *games = json::Get(root, "games");
    if (!yyjson_is_arr(games)) return fail("no games");
    size_t i, n;
    yyjson_val *item;
    yyjson_arr_foreach(games, i, n, item) {
        std::string id = yyjson_is_str(item) ? json::Str(item) : json::Str(item, "id");
        if (!ValidPackId(id)) return fail("\"" + id + "\" is not a game's id");
        if (std::find(index.games.begin(), index.games.end(), id) != index.games.end()) return fail(id + " is listed twice");
        index.games.push_back(std::move(id));
    }
    if (index.games.empty()) return fail("no games");
    return index;
}

const GamePack *PackSet::Find(std::string_view id) const {
    for (const GamePack &g : games_)
        if (g.id == id) return &g;
    return nullptr;
}

std::vector<GameFiles> PackSet::Files() const {
    std::vector<GameFiles> out;
    for (const GamePack &g : games_) out.push_back(g.files);
    return out;
}

std::vector<i18n::GameTextFile> PackSet::Texts() const {
    std::vector<i18n::GameTextFile> out;
    for (const GamePack &g : games_)
        for (const auto &[code, text] : g.texts) out.push_back({g.id, code, text});
    return out;
}

std::string_view PackSet::Art(std::string_view id, std::string_view kind) const {
    const GamePack *g = Find(id);
    if (!g) return {};
    const auto it = g->art.find(kind);
    return it == g->art.end() ? std::string_view() : it->second;
}

bool PackSet::Read(const fs::path &folder, const std::string &id, std::string *error, const Change &change) {
    auto fail = [&](const std::string &why) {
        if (error) *error = id + ": " + why;
        return false;
    };
    const fs::path dir = folder / id;
    auto manifest = ReadBytes(dir / "recomplauncher.json"), infinity = ReadBytes(dir / "infinity.json");
    if (!manifest || !infinity) return fail("recomplauncher.json or infinity.json is not there");
    if (change) change(*manifest, *infinity);
    const BuiltInCatalog parsed({{*manifest, *infinity}});
    if (parsed.All().empty()) return fail(parsed.Errors().empty() ? "not a game" : parsed.Errors().front());
    if (parsed.All().front().Id() != id) return fail("infinity.json says it is " + parsed.All().front().Id());
    GamePack pack;
    pack.id = id;
    pack.files = {Keep(std::move(*manifest)), Keep(std::move(*infinity))};
    for (const char *kind : {"square", "hero", "logo", "cover"})
        for (const char *ext : {".png", ".jpg"}) // (the player's own games may have either)
            if (auto bytes = ReadBytes(dir / "art" / (std::string(kind) + ext))) pack.art.emplace(kind, Keep(std::move(*bytes)));
    std::error_code ec;
    for (auto it = fs::directory_iterator(dir / "i18n", ec); !ec && it != fs::directory_iterator(); it.increment(ec))
        if (it->path().extension() == ".lang")
            if (auto text = ReadBytes(it->path())) pack.texts.emplace(platform::ToUtf8(it->path().stem()), Keep(std::move(*text)));
    games_.push_back(std::move(pack));
    return true;
}

PackSet ReadPackFolder(const fs::path &folder, std::vector<std::string> *errors) {
    PackSet out;
    std::string error;
    const auto index = ReadIndex(folder, &error);
    if (!index) {
        if (errors) errors->push_back(error);
        return out;
    }
    out.SetRevision(index->revision);
    for (const std::string &id : index->games)
        if (!out.Read(folder, id, &error) && errors) errors->push_back(error);
    return out;
}

} // namespace infinity::core::games
