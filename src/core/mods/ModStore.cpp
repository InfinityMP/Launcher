#include "core/mods/ModStore.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <system_error>

#include <yyjson.h>

#include "core/games/JsonRead.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "core/settings/Ini.h"

namespace infinity::core::mods {

namespace fs = std::filesystem;
namespace json = games::json;
namespace log = core::log;

namespace {

constexpr const char *kOriginFile = ".gamebanana/info.json";

std::string ReadText(const fs::path &file, size_t most = 1 << 20) {
    std::error_code ec;
    if (!fs::is_regular_file(file, ec) || fs::file_size(file, ec) > most) return {};
    std::ifstream in(file, std::ios::binary);
    std::ostringstream s;
    s << in.rdbuf();
    return s.str();
}

bool SameText(std::string_view a, std::string_view b) {
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

std::string Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return std::string(s);
}

// The key as the file spells it (the recomps read keys without letter case) and its value; empty key: not there.
std::pair<std::string, std::string> FindKey(const std::string &text, const std::string &key) {
    std::istringstream in(text);
    std::string line;
    while (std::getline(in, line)) {
        const std::string t = Trim(line);
        if (t.empty() || t.front() == '#' || t.front() == ';' || t.front() == '[') continue;
        const size_t eq = t.find('=');
        if (eq == std::string::npos) continue;
        const std::string k = Trim(std::string_view(t).substr(0, eq));
        if (!SameText(k, key)) continue;
        std::string v = Trim(std::string_view(t).substr(eq + 1));
        if (v.size() >= 2 && v.front() == '"' && v.back() == '"') v = v.substr(1, v.size() - 2);
        return {k, v};
    }
    return {};
}

// What a mod says of itself (mod.json, as the recomps and their mods write it).
void ReadOwnFile(const fs::path &dir, InstalledMod &mod) {
    const std::string text = ReadText(dir / "mod.json");
    if (text.empty()) return;
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    std::string name = json::Str(root, "name");
    if (name.empty()) name = json::Str(root, "title");
    if (!name.empty()) mod.name = name;
    mod.version = json::Str(root, "version");
    mod.author = json::Str(root, "author");
    if (mod.author.empty()) {
        const std::vector<std::string> authors = json::Strings(root, "authors");
        for (const std::string &a : authors) mod.author += (mod.author.empty() ? "" : ", ") + a;
    }
    mod.description = json::Str(root, "description");
}

} // namespace

std::vector<std::string> SplitModList(std::string_view text) {
    std::vector<std::string> out;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(',', start);
        if (end == std::string_view::npos) end = text.size();
        const std::string name = Trim(text.substr(start, end - start));
        if (!name.empty() && std::find(out.begin(), out.end(), name) == out.end()) out.push_back(name);
        start = end + 1;
    }
    return out;
}

std::string WriteOrigin(const ModOrigin &o) {
    yyjson_mut_doc *doc = yyjson_mut_doc_new(nullptr);
    yyjson_mut_val *root = yyjson_mut_obj(doc);
    yyjson_mut_doc_set_root(doc, root);
    auto text = [&](const char *key, const std::string &value) {
        if (!value.empty()) yyjson_mut_obj_add_strncpy(doc, root, key, value.data(), value.size());
    };
    auto number = [&](const char *key, int64_t value) {
        if (value >= 0) yyjson_mut_obj_add_int(doc, root, key, value);
    };
    text("source", "gamebanana");
    number("id", o.id);
    text("name", o.name);
    text("author", o.author);
    text("version", o.version);
    text("category", o.category);
    text("license", o.license);
    text("url", o.url);
    text("text", o.text);
    number("file_id", o.file_id);
    text("file_name", o.file_name);
    number("file_size", static_cast<int64_t>(o.file_size));
    number("likes", o.likes);
    number("downloads", o.downloads);
    number("views", o.views);
    text("thumb_url", o.thumb_url);
    number("installed", o.installed);
    size_t len = 0;
    char *out = yyjson_mut_write(doc, YYJSON_WRITE_PRETTY, &len);
    std::string result = out ? std::string(out, len) + "\n" : std::string();
    free(out);
    yyjson_mut_doc_free(doc);
    return result;
}

std::optional<ModOrigin> ReadOrigin(std::string_view text) {
    const json::Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root) || json::Str(root, "source") != "gamebanana") return std::nullopt;
    ModOrigin o;
    auto number = [&](const char *key, int fallback) {
        yyjson_val *v = json::Get(root, key);
        return yyjson_is_int(v) ? static_cast<int>(yyjson_get_sint(v)) : fallback;
    };
    o.id = number("id", 0);
    o.name = json::Str(root, "name");
    o.author = json::Str(root, "author");
    o.version = json::Str(root, "version");
    o.category = json::Str(root, "category");
    o.license = json::Str(root, "license");
    o.url = json::Str(root, "url");
    o.text = json::Str(root, "text");
    o.file_id = number("file_id", 0);
    o.file_name = json::Str(root, "file_name");
    o.file_size = json::U64(root, "file_size");
    o.likes = number("likes", -1);
    o.downloads = number("downloads", -1);
    o.views = number("views", -1);
    o.thumb_url = json::Str(root, "thumb_url");
    if (yyjson_val *v = json::Get(root, "installed"); yyjson_is_int(v)) o.installed = yyjson_get_sint(v);
    return o;
}

std::vector<std::string> FolderModStore::Enabled() const {
    if (spec_.list_file.empty()) return {};
    return SplitModList(FindKey(ReadText(spec_.list_file), spec_.list_key).second);
}

bool FolderModStore::WriteEnabled(const std::vector<std::string> &names) const {
    std::string joined;
    for (const std::string &n : names) joined += (joined.empty() ? "" : ",") + n;
    // the key as the file spells it, else ours; an empty list leaves the key out
    const auto [spelled, value] = FindKey(ReadText(spec_.list_file), spec_.list_key);
    settings::IniChange change;
    change.section = spec_.list_section;
    change.key = spelled.empty() ? spec_.list_key : spelled;
    change.value = joined;
    return settings::EditIniFile(spec_.list_file, {change});
}

bool FolderModStore::Known(const std::string &folder) const {
    if (folder.empty() || folder.front() == '.' || folder.find_first_of("/\\:") != std::string::npos || folder == "..") return false;
    std::error_code ec;
    return fs::is_directory(spec_.mods_dir / platform::FromUtf8(folder), ec);
}

std::vector<InstalledMod> FolderModStore::List() const {
    std::vector<InstalledMod> mods;
    std::error_code ec;
    const std::vector<std::string> enabled = Enabled();
    for (const fs::directory_entry &e : fs::directory_iterator(spec_.mods_dir, ec)) {
        std::error_code dir_ec;
        if (!e.is_directory(dir_ec)) continue;
        const std::string folder = platform::ToUtf8(e.path().filename());
        if (folder.empty() || folder.front() == '.') continue; // the recomps' own (.merged) and ours (a mod being unpacked)
        InstalledMod mod;
        mod.folder = mod.name = folder;
        mod.ours = !spec_.ours_id.empty() && folder == spec_.ours_id;
        if (const std::string text = ReadText(e.path() / kOriginFile); !text.empty()) mod.origin = ReadOrigin(text);
        if (mod.origin && !mod.origin->name.empty()) mod.name = mod.origin->name, mod.version = mod.origin->version, mod.author = mod.origin->author;
        ReadOwnFile(e.path(), mod);
        if (mod.ours && !spec_.ours_name.empty()) mod.name = spec_.ours_name;
        if (mod.description.empty() && mod.origin) mod.description = mod.origin->text;
        for (const fs::directory_entry &part : fs::directory_iterator(e.path(), dir_ec)) {
            const std::string name = platform::ToUtf8(part.path().filename());
            for (const std::string &m : spec_.markers)
                if (SameText(name, m)) mod.parts.push_back(m);
        }
        std::sort(mod.parts.begin(), mod.parts.end());
        mod.enabled = mod.ours || !CanSwitch() || std::find(enabled.begin(), enabled.end(), folder) != enabled.end();
        mods.push_back(std::move(mod));
    }
    std::sort(mods.begin(), mods.end(), [](const InstalledMod &a, const InstalledMod &b) {
        if (a.ours != b.ours) return a.ours;
        return std::lexicographical_compare(a.name.begin(), a.name.end(), b.name.begin(), b.name.end(), [](char x, char y) {
            return std::tolower(static_cast<unsigned char>(x)) < std::tolower(static_cast<unsigned char>(y));
        });
    });
    return mods;
}

bool FolderModStore::SetEnabled(const std::string &folder, bool on, std::string *error) {
    if (folder == spec_.ours_id && !spec_.ours_id.empty()) {
        if (error) *error = "ours";
        return false;
    }
    if (!Known(folder) || !CanSwitch()) {
        if (error) *error = "unknown";
        return false;
    }
    std::vector<std::string> names = Enabled();
    names.erase(std::remove(names.begin(), names.end(), folder), names.end());
    if (on) names.push_back(folder); // the last one wins a file two mods change, as the recomps read the list
    if (!WriteEnabled(names)) {
        if (error) *error = "write";
        return false;
    }
    log::Info("mods: {} {}", folder, on ? "on" : "off");
    return true;
}

bool FolderModStore::Remove(const std::string &folder, std::string *error) {
    if (folder == spec_.ours_id && !spec_.ours_id.empty()) {
        if (error) *error = "ours";
        return false;
    }
    if (!Known(folder)) {
        if (error) *error = "unknown";
        return false;
    }
    const fs::path dir = spec_.mods_dir / platform::FromUtf8(folder);
    std::error_code ec;
    // a link to somewhere else is taken away, never what it points at
    if (fs::is_symlink(dir, ec)) fs::remove(dir, ec);
    else fs::remove_all(dir, ec);
    if (ec) {
        if (error) *error = "delete";
        log::Warning("mods: {} not deleted: {}", platform::ToUtf8(dir), ec.message());
        return false;
    }
    if (CanSwitch()) {
        std::vector<std::string> names = Enabled();
        if (std::find(names.begin(), names.end(), folder) != names.end()) {
            names.erase(std::remove(names.begin(), names.end(), folder), names.end());
            WriteEnabled(names);
        }
    }
    log::Info("mods: {} removed", folder);
    return true;
}

} // namespace infinity::core::mods
