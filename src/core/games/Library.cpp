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

std::string WriteLibraryJson(const std::vector<LibraryEntry> &entries, const fs::path &folder) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    yyjson_mut_obj_add_int(doc, root, "format", 1);
    if (!folder.empty()) yyjson_mut_obj_add_strcpy(doc, root, "folder", platform::ToUtf8(folder).c_str());
    yyjson_mut_val *games = yyjson_mut_arr(doc), *removed = yyjson_mut_arr(doc);
    for (const LibraryEntry &e : entries) {
        if (e.gone) { // apart from the games: a launcher that does not know them would show them
            yyjson_mut_val *g = yyjson_mut_obj(doc);
            yyjson_mut_obj_add_strcpy(doc, g, "game", e.game_id.c_str());
            yyjson_mut_obj_add_strcpy(doc, g, "install", platform::ToUtf8(e.install).c_str());
            yyjson_mut_obj_add_strcpy(doc, g, "mod_sha256", e.mod_sha256.c_str());
            yyjson_mut_obj_add_strcpy(doc, g, "mod_version", e.mod_version.c_str());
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
        if (!e.accepted.empty()) {
            yyjson_mut_val *accepted = yyjson_mut_obj(doc);
            for (const auto &[id, url] : e.accepted) yyjson_mut_obj_add(accepted, yyjson_mut_strcpy(doc, id.c_str()), yyjson_mut_strcpy(doc, url.c_str()));
            yyjson_mut_obj_add_val(doc, g, "accepted", accepted);
        }
        yyjson_mut_arr_append(games, g);
    }
    yyjson_mut_obj_add_val(doc, root, "games", games);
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
    yyjson_arr_foreach(games, i, n, g) {
        LibraryEntry e;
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
        e.accepted = Map(g, "accepted");
        if (!e.game_id.empty() && !e.install.empty()) out.push_back(std::move(e));
    }
    if (yyjson_val *removed = Get(doc.Root(), "removed"); yyjson_is_arr(removed)) {
        yyjson_arr_foreach(removed, i, n, g) {
            LibraryEntry e;
            e.gone = true;
            e.game_id = Str(g, "game"), e.install = platform::FromUtf8(Str(g, "install"));
            e.mod_sha256 = Str(g, "mod_sha256"), e.mod_version = Str(g, "mod_version");
            if (!e.game_id.empty() && !e.mod_version.empty()) out.push_back(std::move(e));
        }
    }
    return out;
}

fs::path ReadLibraryFolder(std::string_view text) {
    const Doc doc(text);
    return platform::FromUtf8(Str(doc.Root(), "folder"));
}

JsonLibraryStore::JsonLibraryStore(fs::path file) : file_(std::move(file)) {
    std::ifstream in(file_, std::ios::binary);
    if (!in) return;
    std::ostringstream s;
    s << in.rdbuf();
    folder_ = ReadLibraryFolder(s.str());
}

bool JsonLibraryStore::SaveFolder(const fs::path &folder) {
    const std::vector<LibraryEntry> entries = Load();
    folder_ = folder;
    return Save(entries);
}

std::vector<LibraryEntry> JsonLibraryStore::Load() {
    std::ifstream in(file_, std::ios::binary);
    if (!in) return {};
    std::ostringstream s;
    s << in.rdbuf();
    folder_ = ReadLibraryFolder(s.str());
    return ReadLibraryJson(s.str());
}

bool JsonLibraryStore::Save(const std::vector<LibraryEntry> &entries) {
    std::error_code ec;
    fs::create_directories(file_.parent_path(), ec);
    fs::path temp = file_;
    temp += ".tmp";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        const std::string text = WriteLibraryJson(entries, folder_);
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        if (!out.flush()) return false;
    }
    fs::rename(temp, file_, ec);
    return !ec;
}

} // namespace infinity::core::games
