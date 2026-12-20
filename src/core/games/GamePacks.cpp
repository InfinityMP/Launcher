#include "core/games/GamePacks.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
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

// A library downloaded in an earlier run takes the place of the one before.
void PutNextInPlace(const fs::path &data_dir) {
    const fs::path now = PackFolder(data_dir), next = NextPackFolder(data_dir), old = fs::path(now.native() + fs::path(".old").native());
    std::error_code ec;
    if (!fs::exists(next, ec)) {
        if (!fs::exists(now, ec) && fs::exists(old, ec)) fs::rename(old, now, ec); // stopped between the two renames
        return;
    }
    if (!fs::exists(next / kIndex, ec)) { // its download was cut short
        fs::remove_all(next, ec);
        return;
    }
    fs::remove_all(old, ec);
    ec.clear();
    if (fs::exists(now, ec)) fs::rename(now, old, ec);
    if (!ec) fs::rename(next, now, ec);
    if (ec) {
        log::Warning("game library: the new one could not be put in place: {}", ec.message());
        std::error_code back;
        if (!fs::exists(now, back)) fs::rename(old, now, back);
        return;
    }
    fs::remove_all(old, ec);
}

} // namespace

const PackIndex::Entry *PackIndex::Find(std::string_view id) const {
    for (const Entry &e : games)
        if (e.id == id) return &e;
    return nullptr;
}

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
        PackIndex::Entry e;
        if (yyjson_is_str(item)) e.id = json::Str(item);
        else {
            e.id = json::Str(item, "id"), e.url = json::Str(item, "url"), e.sha256 = json::Str(item, "sha256");
            e.size = json::U64(item, "size"), e.min_launcher = json::Str(item, "min_launcher");
        }
        if (!ValidPackId(e.id)) return fail("\"" + e.id + "\" is not a game's id");
        if (index.Find(e.id)) return fail(e.id + " is listed twice");
        index.games.push_back(std::move(e));
    }
    if (index.games.empty()) return fail("no games");
    return index;
}

std::string WritePackIndex(const PackIndex &index) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_obj(doc), *games = yyjson_mut_arr(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "format", 1);
    yyjson_mut_obj_add_sint(doc, root, "revision", index.revision);
    yyjson_mut_obj_add_val(doc, root, "games", games);
    for (const PackIndex::Entry &e : index.games) {
        yyjson_mut_val *g = yyjson_mut_arr_add_obj(doc, games);
        yyjson_mut_obj_add_strcpy(doc, g, "id", e.id.c_str());
        yyjson_mut_obj_add_strcpy(doc, g, "url", e.url.c_str());
        yyjson_mut_obj_add_uint(doc, g, "size", e.size);
        yyjson_mut_obj_add_strcpy(doc, g, "sha256", e.sha256.c_str());
        if (!e.min_launcher.empty()) yyjson_mut_obj_add_strcpy(doc, g, "min_launcher", e.min_launcher.c_str());
    }
    size_t size = 0;
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &size);
    std::string out = text ? std::string(text, size) + "\n" : std::string();
    free(text);
    yyjson_mut_doc_free(doc);
    return out;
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

bool PackSet::Read(const fs::path &folder, const std::string &id, std::string *error) {
    auto fail = [&](const std::string &why) {
        if (error) *error = id + ": " + why;
        return false;
    };
    const fs::path dir = folder / id;
    auto manifest = ReadBytes(dir / "recomplauncher.json"), infinity = ReadBytes(dir / "infinity.json");
    if (!manifest || !infinity) return fail("recomplauncher.json or infinity.json is not there");
    const BuiltInCatalog parsed({{*manifest, *infinity}});
    if (parsed.All().empty()) return fail(parsed.Errors().empty() ? "not a game" : parsed.Errors().front());
    if (parsed.All().front().Id() != id) return fail("infinity.json says it is " + parsed.All().front().Id());
    GamePack pack;
    pack.id = id;
    pack.files = {Keep(std::move(*manifest)), Keep(std::move(*infinity))};
    for (const char *kind : {"square", "hero", "logo", "cover"})
        if (auto png = ReadBytes(dir / "art" / (std::string(kind) + ".png"))) pack.art.emplace(kind, Keep(std::move(*png)));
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
    for (const PackIndex::Entry &e : index->games)
        if (!out.Read(folder, e.id, &error) && errors) errors->push_back(error);
    return out;
}

PackSet ChoosePacks(const fs::path &data_dir, const PackSet &builtin) {
    auto built_in = [&] { return PackSet(builtin.Revision(), builtin.Games()); };
    if (data_dir.empty()) return built_in();
    PutNextInPlace(data_dir);
    const fs::path folder = PackFolder(data_dir);
    std::error_code ec;
    if (!fs::exists(folder, ec)) return built_in();
    std::string error;
    const auto index = ReadIndex(folder, &error);
    if (!index) {
        log::Warning("game library: {}; the built-in one is used", error);
        return built_in();
    }
    if (index->revision <= builtin.Revision()) return built_in(); // a newer launcher came with a newer one
    PackSet out;
    out.SetRevision(index->revision);
    for (const PackIndex::Entry &e : index->games) {
        if (out.Read(folder, e.id, &error)) continue;
        log::Warning("game library: {}", error);
        if (const GamePack *own = builtin.Find(e.id)) out.Add(*own);
    }
    if (out.Games().empty()) return built_in();
    log::Info("game library: revision {} ({} games)", out.Revision(), out.Games().size());
    return out;
}

fs::path PackFolder(const fs::path &data_dir) { return data_dir / "game-library"; }
fs::path NextPackFolder(const fs::path &data_dir) { return data_dir / "game-library.next"; }

} // namespace infinity::core::games
