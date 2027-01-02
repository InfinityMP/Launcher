#include "core/games/Library.h"

#include <fstream>
#include <sstream>
#include <system_error>

#include "core/games/JsonRead.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
using namespace json;

std::string_view OriginName(LibraryEntry::Origin o) {
    switch (o) {
    case LibraryEntry::Origin::Infinity: return "infinity";
    case LibraryEntry::Origin::RecompLauncher: return "recomplauncher";
    case LibraryEntry::Origin::Folder: return "folder";
    }
    return "folder";
}

LibraryEntry::TakenMod LibraryEntry::Taken(const std::string &app) const {
    if (mod_app.empty() || mod_app == app) return {mod_sha256, mod_version};
    const auto it = other_mods.find(app);
    return it == other_mods.end() ? TakenMod{} : it->second;
}

void LibraryEntry::Take(const std::string &app, TakenMod mod) {
    if (!mod_app.empty() && mod_app != app) other_mods[mod_app] = {mod_sha256, mod_version};
    other_mods.erase(app);
    mod_app = app, mod_sha256 = std::move(mod.sha256), mod_version = std::move(mod.version);
}

namespace {

void WriteTaken(yyjson_mut_doc *doc, yyjson_mut_val *g, const LibraryEntry &e) {
    if (!e.mod_app.empty()) yyjson_mut_obj_add_strcpy(doc, g, "mod_app", e.mod_app.c_str());
    if (e.other_mods.empty()) return;
    yyjson_mut_val *others = yyjson_mut_obj(doc);
    for (const auto &[app, mod] : e.other_mods) {
        yyjson_mut_val *m = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strcpy(doc, m, "sha256", mod.sha256.c_str());
        yyjson_mut_obj_add_strcpy(doc, m, "version", mod.version.c_str());
        yyjson_mut_obj_add(others, yyjson_mut_strcpy(doc, app.c_str()), m);
    }
    yyjson_mut_obj_add_val(doc, g, "other_mods", others);
}

void ReadTaken(yyjson_val *g, LibraryEntry &e) {
    e.mod_app = Str(g, "mod_app");
    yyjson_val *others = Get(g, "other_mods"), *app, *mod;
    size_t i, n;
    if (yyjson_is_obj(others))
        yyjson_obj_foreach(others, i, n, app, mod) e.other_mods[Str(app)] = {Str(mod, "sha256"), Str(mod, "version")};
}

} // namespace

std::string WriteLibraryJson(const std::vector<LibraryEntry> &entries, const fs::path &folder, const GameApps &apps, const AgreedApps &agreed) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "format", 1);
    if (!folder.empty()) yyjson_mut_obj_add_strcpy(doc, root, "folder", platform::ToUtf8(folder).c_str());
    const auto add_map = [&](const char *key, const auto &map) {
        if (map.empty()) return;
        yyjson_mut_val *out = yyjson_mut_obj(doc);
        for (const auto &[k, v] : map) yyjson_mut_obj_add(out, yyjson_mut_strcpy(doc, k.c_str()), yyjson_mut_strcpy(doc, v.c_str()));
        yyjson_mut_obj_add_val(doc, root, key, out);
    };
    add_map("apps", apps);
    add_map("community_apps", agreed);
    yyjson_mut_val *games = yyjson_mut_arr(doc), *removed = yyjson_mut_arr(doc), *aside = yyjson_mut_arr(doc);
    for (const LibraryEntry &e : entries) {
        if (e.gone) { // apart from the games: a launcher that does not know them would show them
            yyjson_mut_val *g = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strcpy(doc, g, "game", e.game_id.c_str());
            yyjson_mut_obj_add_strcpy(doc, g, "install", platform::ToUtf8(e.install).c_str());
            yyjson_mut_obj_add_strcpy(doc, g, "mod_sha256", e.mod_sha256.c_str());
            yyjson_mut_obj_add_strcpy(doc, g, "mod_version", e.mod_version.c_str());
            if (!e.recomp.empty()) yyjson_mut_obj_add_strcpy(doc, g, "recomp", e.recomp.c_str());
            WriteTaken(doc, g, e);
            yyjson_mut_arr_append(removed, g);
            continue;
        }
        yyjson_mut_val *g = yyjson_mut_obj(doc);
        yyjson_mut_obj_add_strcpy(doc, g, "game", e.game_id.c_str());
        yyjson_mut_obj_add_strcpy(doc, g, "install", platform::ToUtf8(e.install).c_str());
        yyjson_mut_obj_add_strcpy(doc, g, "origin", std::string(OriginName(e.origin)).c_str());
        yyjson_mut_obj_add_strcpy(doc, g, "copy", platform::ToUtf8(e.copy).c_str());
        yyjson_mut_obj_add_strcpy(doc, g, "package", e.package.c_str());
        if (!e.package_sha256.empty()) yyjson_mut_obj_add_strcpy(doc, g, "package_sha256", e.package_sha256.c_str());
        if (!e.package_version.empty()) yyjson_mut_obj_add_strcpy(doc, g, "package_version", e.package_version.c_str());
        yyjson_mut_obj_add_strcpy(doc, g, "runner", e.runner.c_str());
        if (e.in_place) yyjson_mut_obj_add_bool(doc, g, "in_place", true);
        if (e.held) yyjson_mut_obj_add_bool(doc, g, "held", true);
        if (!e.mod_held.empty()) yyjson_mut_obj_add_strcpy(doc, g, "mod_held", e.mod_held.c_str());
        if (!e.mod_sha256.empty()) yyjson_mut_obj_add_strcpy(doc, g, "mod_sha256", e.mod_sha256.c_str());
        if (!e.mod_version.empty()) yyjson_mut_obj_add_strcpy(doc, g, "mod_version", e.mod_version.c_str());
        WriteTaken(doc, g, e);
        if (e.rebuild) yyjson_mut_obj_add_bool(doc, g, "rebuild", true);
        if (!e.built.empty()) yyjson_mut_obj_add_strcpy(doc, g, "built", e.built.c_str());
        if (e.pre_releases) yyjson_mut_obj_add_bool(doc, g, "pre_releases", true);
        if (e.hidden) yyjson_mut_obj_add_bool(doc, g, "hidden", true);
        // the player's own places, only those set
        auto own = [&](const char *key, const fs::path &path) {
            if (!path.empty()) yyjson_mut_obj_add_strcpy(doc, g, key, platform::ToUtf8(path).c_str());
        };
        own("program", e.paths.program);
        own("mods", e.paths.mods);
        own("data", e.paths.data);
        if (!e.inputs.empty()) {
            yyjson_mut_val *inputs = yyjson_mut_obj(doc);
            for (const auto &[id, path] : e.inputs)
                yyjson_mut_obj_add(inputs, yyjson_mut_strcpy(doc, id.c_str()), yyjson_mut_strcpy(doc, platform::ToUtf8(path).c_str()));
            yyjson_mut_obj_add_val(doc, g, "inputs", inputs);
        }
        if (!e.declined.empty()) {
            yyjson_mut_val *declined = yyjson_mut_arr(doc);
            for (const std::string &sha : e.declined) yyjson_mut_arr_add_strcpy(doc, declined, sha.c_str());
            yyjson_mut_obj_add_val(doc, g, "declined", declined);
        }
        if (!e.accepted.empty()) {
            yyjson_mut_val *accepted = yyjson_mut_obj(doc);
            for (const auto &[id, url] : e.accepted) yyjson_mut_obj_add(accepted, yyjson_mut_strcpy(doc, id.c_str()), yyjson_mut_strcpy(doc, url.c_str()));
            yyjson_mut_obj_add_val(doc, g, "accepted", accepted);
        }
        if (!e.extras.empty()) {
            yyjson_mut_val *extras = yyjson_mut_obj(doc);
            for (const auto &[id, on] : e.extras) yyjson_mut_obj_add(extras, yyjson_mut_strcpy(doc, id.c_str()), yyjson_mut_bool(doc, on));
            yyjson_mut_obj_add_val(doc, g, "extras", extras);
        }
        if (!e.recomp.empty()) yyjson_mut_obj_add_strcpy(doc, g, "recomp", e.recomp.c_str());
        if (!e.aside.empty()) yyjson_mut_obj_add_strcpy(doc, g, "app", e.aside.c_str()); // apart too: a game has one entry among the games
        yyjson_mut_arr_append(e.aside.empty() ? games : aside, g);
    }
    yyjson_mut_obj_add_val(doc, root, "games", games);
    if (yyjson_mut_arr_size(aside) > 0) yyjson_mut_obj_add_val(doc, root, "aside", aside);
    if (yyjson_mut_arr_size(removed) > 0) yyjson_mut_obj_add_val(doc, root, "removed", removed);
    size_t len = 0;
    char *text = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY_TWO_SPACES, &len);
    std::string out = text ? std::string(text, len) + "\n" : std::string();
    free(text);
    yyjson_mut_doc_free(doc);
    return out;
}

std::vector<LibraryEntry> ReadLibraryJson(std::string_view text) {
    std::vector<LibraryEntry> out;
    const Doc doc(text);
    yyjson_val *games = Get(doc.Root(), "games");
    if (!yyjson_is_arr(games)) return out;
    size_t i, n;
    yyjson_val *g;
    const auto read = [&out](yyjson_val *g, bool aside) {
        LibraryEntry e;
        if (aside) e.aside = Str(g, "app");
        if (aside && e.aside.empty()) return;
        e.recomp = Str(g, "recomp");
        e.game_id = Str(g, "game");
        e.install = platform::FromUtf8(Str(g, "install"));
        const std::string origin = Str(g, "origin");
        e.origin = origin == "infinity"         ? LibraryEntry::Origin::Infinity
                   : origin == "recomplauncher" ? LibraryEntry::Origin::RecompLauncher
                                                : LibraryEntry::Origin::Folder;
        e.copy = platform::FromUtf8(Str(g, "copy"));
        e.package = Str(g, "package");
        e.package_sha256 = Str(g, "package_sha256");
        e.package_version = Str(g, "package_version");
        e.runner = Str(g, "runner");
        e.in_place = Bool(g, "in_place");
        e.held = Bool(g, "held");
        e.mod_held = Str(g, "mod_held");
        e.mod_sha256 = Str(g, "mod_sha256"), e.mod_version = Str(g, "mod_version");
        ReadTaken(g, e);
        e.rebuild = Bool(g, "rebuild"), e.built = Str(g, "built");
        e.pre_releases = Bool(g, "pre_releases");
        e.hidden = Bool(g, "hidden");
        e.paths.program = platform::FromUtf8(Str(g, "program"));
        e.paths.mods = platform::FromUtf8(Str(g, "mods"));
        e.paths.data = platform::FromUtf8(Str(g, "data"));
        if (yyjson_val *inputs = Get(g, "inputs"); yyjson_is_obj(inputs)) {
            size_t k, count;
            yyjson_val *id, *path;
            yyjson_obj_foreach(inputs, k, count, id, path)
                if (yyjson_is_str(path)) e.inputs[yyjson_get_str(id)] = platform::FromUtf8(yyjson_get_str(path));
        }
        e.accepted = Map(g, "accepted"), e.declined = Strings(g, "declined");
        for (const auto &[id, on] : Map(g, "extras")) e.extras[id] = on == "true";
        if (!e.game_id.empty() && !e.install.empty()) out.push_back(std::move(e));
    };
    yyjson_arr_foreach(games, i, n, g) read(g, false);
    if (yyjson_val *aside = Get(doc.Root(), "aside"); yyjson_is_arr(aside)) yyjson_arr_foreach(aside, i, n, g) read(g, true);
    if (yyjson_val *removed = Get(doc.Root(), "removed"); yyjson_is_arr(removed)) {
        yyjson_arr_foreach(removed, i, n, g) {
            LibraryEntry e;
            e.gone = true;
            e.game_id = Str(g, "game"), e.install = platform::FromUtf8(Str(g, "install"));
            e.mod_sha256 = Str(g, "mod_sha256"), e.mod_version = Str(g, "mod_version"), e.recomp = Str(g, "recomp");
            ReadTaken(g, e);
            if (!e.game_id.empty() && !e.mod_version.empty()) out.push_back(std::move(e));
        }
    }
    return out;
}

fs::path ReadLibraryFolder(std::string_view text) {
    const Doc doc(text);
    return platform::FromUtf8(Str(doc.Root(), "folder"));
}

GameApps ReadLibraryApps(std::string_view text) {
    const Doc doc(text);
    GameApps out;
    for (auto &[game, app] : Map(doc.Root(), "apps")) out.emplace(game, app);
    return out;
}

AgreedApps ReadLibraryAgreed(std::string_view text) {
    const Doc doc(text);
    AgreedApps out;
    for (auto &[app, developer] : Map(doc.Root(), "community_apps")) out.emplace(app, developer);
    return out;
}

void JsonLibraryStore::ReadRest(std::string_view text) { folder_ = ReadLibraryFolder(text), apps_ = ReadLibraryApps(text), agreed_ = ReadLibraryAgreed(text); }

JsonLibraryStore::JsonLibraryStore(fs::path file) : file_(std::move(file)) {
    std::ifstream in(file_, std::ios::binary);
    if (!in) return;
    std::ostringstream s;
    s << in.rdbuf();
    ReadRest(s.str());
}

bool JsonLibraryStore::SaveFolder(const fs::path &folder) {
    const std::vector<LibraryEntry> entries = Load();
    folder_ = folder;
    return Save(entries);
}

bool JsonLibraryStore::SaveApps(const GameApps &apps) {
    const std::vector<LibraryEntry> entries = Load();
    apps_ = apps;
    return Save(entries);
}

bool JsonLibraryStore::SaveAgreed(const AgreedApps &agreed) {
    const std::vector<LibraryEntry> entries = Load();
    agreed_ = agreed;
    return Save(entries);
}

std::vector<LibraryEntry> JsonLibraryStore::Load() {
    std::ifstream in(file_, std::ios::binary);
    if (!in) return {};
    std::ostringstream s;
    s << in.rdbuf();
    ReadRest(s.str());
    return ReadLibraryJson(s.str());
}

bool JsonLibraryStore::Save(const std::vector<LibraryEntry> &entries) {
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    fs::path temp = file_;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        const std::string text = WriteLibraryJson(entries, folder_, apps_, agreed_);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out.flush()) return false;
    }
    fs::rename(temp, file_, ec);
    return !ec;
}

} // namespace infinity::core::games
