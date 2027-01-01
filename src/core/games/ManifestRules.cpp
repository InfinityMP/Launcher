#include "core/games/ManifestRules.h"

#include <algorithm>
#include <cctype>
#include <initializer_list>
#include <set>
#include <string_view>

#include "core/games/GameDescriptor.h"
#include "core/games/GamePacks.h"
#include "core/games/JsonRead.h"

namespace infinity::core::games {

namespace {

constexpr int kDeepest = 32;
// The keys whose texts are files and folders.
constexpr std::string_view kPaths[] = {"program", "version_file", "file", "mods_dir", "proof", "done", "not_done", "dir", "settings", "server_file",
                                       "path", "data", "data_places", "folder", "start_in", "copy_named_in", "copy", "changed_file"};

bool Has(std::string_view text, std::initializer_list<std::string_view> any) {
    return std::any_of(any.begin(), any.end(), [&](std::string_view a) { return text.find(a) != std::string_view::npos; });
}
bool Begins(std::string_view text, std::initializer_list<std::string_view> any) {
    return std::any_of(any.begin(), any.end(), [&](std::string_view a) { return text.starts_with(a); });
}
bool Blank(std::string_view text) { return text.find_first_not_of(" \t\r\n") == std::string_view::npos; }
bool Drive(std::string_view p) { return p.size() > 1 && std::isalpha(static_cast<unsigned char>(p[0])) && p[1] == ':'; }

std::string Said(std::string_view text) { return "\"" + std::string(text.substr(0, 80)) + "\""; }

// A part of it that is "..". "{json:../x:key}" leads out as well.
bool LeadsOut(std::string_view text) {
    for (size_t at = 0; at <= text.size();) {
        const size_t end = std::min(text.find_first_of("/\\:{}", at), text.size());
        std::string_view part = text.substr(at, end - at);
        while (part.starts_with(' ')) part.remove_prefix(1);
        while (part.ends_with(' ')) part.remove_suffix(1);
        if (part == "..") return true;
        at = end + 1;
    }
    return false;
}

// A place by itself, whatever the game's folder is.
bool Absolute(std::string_view p) {
    while (Begins(p, {"{exe}", "{lib}"})) p.remove_prefix(5); // on some systems they are nothing
    return Begins(p, {"/", "\\"}) || Drive(p);
}

std::string OfText(std::string_view text, std::string_view key) {
    if (text.find('\0') != std::string_view::npos) return "a text in it has a sign that is none (a zero)";
    if (LeadsOut(text)) return Said(text) + ": a \"..\" leads out of a folder";
    const bool path = std::find(std::begin(kPaths), std::end(kPaths), key) != std::end(kPaths);
    if ((path && Absolute(text)) || (Drive(text) && text.size() > 2 && (text[2] == '/' || text[2] == '\\')))
        return Said(text) + " is a place on one PC. Begin with {install}/ or {data}/";
    if (key == "program" && Begins(text, {"{home}", "{appdata}", "{local}", "{config}", "{documents}", "{json:", "{ini:"}))
        return Said(text) + ": a program is one of the game's own, in {install} or {data}";
    return {};
}

std::string Walk(yyjson_val *value, std::string_view key, int depth) {
    if (depth > kDeepest) return "it is nested too deeply";
    if (yyjson_is_str(value)) return OfText({yyjson_get_str(value), yyjson_get_len(value)}, key);
    size_t i, n;
    yyjson_val *name, *item;
    if (yyjson_is_arr(value)) {
        yyjson_arr_foreach(value, i, n, item) if (auto wrong = Walk(item, key, depth + 1); !wrong.empty()) return wrong;
    } else if (yyjson_is_obj(value)) {
        std::set<std::string_view> seen; // of two, one reader takes the first and another the last
        yyjson_obj_foreach(value, i, n, name, item) {
            const std::string_view k(yyjson_get_str(name), yyjson_get_len(name));
            if (k.find('\0') != std::string_view::npos) return "a key in it has a sign that is none (a zero)";
            if (!seen.insert(k).second) return Said(k) + " is there twice";
            if (auto wrong = Walk(item, k, depth + 1); !wrong.empty()) return wrong;
        }
    }
    return {};
}

// "owner/name", as it goes into an address.
bool IsRepo(std::string_view repo) {
    const size_t slash = repo.find('/');
    const auto plain = [](std::string_view p) {
        return !p.empty() && p.size() <= 100 && std::all_of(p.begin(), p.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; });
    };
    return slash != std::string_view::npos && plain(repo.substr(0, slash)) && plain(repo.substr(slash + 1));
}

// A folder of its own inside the install or the data, for mods.
std::string OfModsDir(yyjson_val *of, const char *key, const char *name) {
    if (!json::Get(of, key)) return {};
    std::string_view rest = "";
    const std::string dir = json::Str(of, key);
    for (const std::string_view in : {"{install}/", "{data}/"})
        if (dir.starts_with(in)) rest = std::string_view(dir).substr(in.size());
    if (Has(rest, {"{json:", "{ini:"}) || rest.find_first_not_of("/\\. ") == std::string_view::npos)
        return "\"" + std::string(name) + "\" is a folder inside {install}/ or {data}/, such as {install}/mods";
    return {};
}

// A file the launcher writes in.
std::string OfWritten(yyjson_val *of, const char *key, const char *name) {
    const std::string file = json::Str(of, key);
    if (!Begins(file, {"{home}"}) && !Has(file, {"{json:", "{ini:", "{input:"})) return {};
    return "\"" + std::string(name) + "\" is a file the launcher writes in: a place of the game's own, in {install}/, {data}/ or a folder of its settings";
}

// How the player's own mods are kept (GameDescriptor.h, ModLoading): what the launcher writes, and where.
std::string OfMods(yyjson_val *mods) {
    if (auto wrong = OfModsDir(mods, "dir", "dir"); !wrong.empty()) return wrong;
    const auto inside = [](const std::string &file) { return Begins(file, {"{install}/", "{data}/", "{mods}/"}); };
    for (const char *key : {"hidden", "refused_files"}) {
        yyjson_val *names = json::Get(mods, key), *name;
        if (!names) continue;
        size_t i, n;
        if (!yyjson_is_arr(names) || yyjson_arr_size(names) > 32) return Said(key) + " is a list of at most 32 names";
        yyjson_arr_foreach(names, i, n, name)
            if (const std::string text = json::Str(name); Blank(text) || Has(text, {"/", "\\", ":"})) return "each of " + Said(key) + " is a name, with * for any run of signs";
    }
    if (json::Get(mods, "changed_file")) {
        if (auto wrong = OfWritten(mods, "changed_file", "changed_file"); !wrong.empty()) return wrong;
        if (!inside(json::Str(mods, "changed_file"))) return "\"changed_file\" is a file in {install}/, {data}/ or {mods}/";
    }
    yyjson_val *list = json::Get(mods, "list");
    if (auto wrong = OfWritten(list, "file", "list"); !wrong.empty()) return wrong;
    const std::string style = json::Str(list, "style");
    if (json::Get(list, "style") && style != "value" && style != "per-mod" && style != "lines" && style != "json")
        return "\"style\" of the list of mods is \"value\", \"per-mod\", \"lines\" or \"json\"";
    if (style != "json") return {};
    const std::string file = json::Str(list, "file"), enabled = json::Get(list, "enabled") ? json::Str(list, "enabled") : "enabled";
    if (!inside(file)) return "the \"file\" of a \"json\" list is in {install}/, {data}/ or {mods}/";
    if (Blank(json::Str(list, "key"))) return "a \"json\" list has its \"key\": the object with the mods";
    if (Blank(enabled)) return "\"enabled\" of the list of mods is the key that says whether a mod is on";
    if (json::Get(list, "order") && (Blank(json::Str(list, "order")) || json::Str(list, "order") == json::Str(list, "key"))) return "\"order\" of the list of mods is a key of its own";
    if (json::Get(list, "copy")) {
        if (auto wrong = OfWritten(list, "copy", "copy"); !wrong.empty()) return wrong;
        if (!inside(json::Str(list, "copy")) || json::Str(list, "copy") == file) return "\"copy\" of the list of mods is another file in {install}/, {data}/ or {mods}/";
    }
    yyjson_val *origin = json::Get(list, "origin"), *name, *key;
    if (origin && !yyjson_is_obj(origin)) return "\"origin\" of the list of mods is an object";
    std::set<std::string> taken{enabled};
    size_t i, n;
    yyjson_obj_foreach(origin, i, n, name, key) {
        static constexpr std::string_view kKnown[] = {"id", "name", "author", "version", "category", "license", "url", "file_id", "file_name", "thumb_url"};
        if (std::find(std::begin(kKnown), std::end(kKnown), json::Str(name)) == std::end(kKnown)) return Said(json::Str(name)) + " is nothing of a mod's \"origin\"";
        if (Blank(json::Str(key)) || !taken.insert(json::Str(key)).second) return "each of a mod's \"origin\" has a key of its own";
    }
    return {};
}

// As the launcher writes the hash of a file it has: it is compared with that.
bool IsHash(std::string_view hash) {
    return hash.size() == 64 && std::all_of(hash.begin(), hash.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

std::string OfPackages(yyjson_val *packages) {
    if (packages && !yyjson_is_obj(packages)) return "\"packages\" is not an object";
    size_t i, n, j, m;
    yyjson_val *system, *list, *file;
    yyjson_obj_foreach(packages, i, n, system, list) {
        if (!ParsePlatform(json::Str(system))) return "\"packages\" is for windows-x64 and linux-x64, not " + Said(json::Str(system));
        yyjson_arr_foreach(list, j, m, file) {
            if (!IsRepo(json::Str(file, "repo"))) return "each file in \"packages\" has its \"repo\", as owner/name";
            if (!IsHash(json::Str(file, "sha256"))) return "each file in \"packages\" has its \"sha256\", in small letters";
        }
    }
    return {};
}

// Repositories that installs from before may say they are of.
std::string OfRepos(yyjson_val *repos, const char *name) {
    const std::string wrong = "\"" + std::string(name) + "\" is a list of repositories on GitHub, each as owner/name";
    if (!repos) return {};
    if (!yyjson_is_arr(repos)) return wrong;
    size_t i, n;
    yyjson_val *repo;
    yyjson_arr_foreach(repos, i, n, repo) if (!IsRepo(json::Str(repo))) return wrong;
    return {};
}

// The titles of a Switch 2 game that each of the setup's files holds.
std::string OfNups(yyjson_val *nups) {
    if (!nups) return {};
    if (!yyjson_is_obj(nups)) return "\"nup_copy\" is an object with \"title_id\" and \"inputs\"";
    const std::string id = json::Str(nups, "title_id");
    if (id.size() != 16 || !std::all_of(id.begin(), id.end(), [](unsigned char c) { return std::isxdigit(c); }) || !id.ends_with("000"))
        return "\"title_id\" in \"nup_copy\" is the base game's: 16 of 0-9 and A-F, the last three 0";
    yyjson_val *inputs = json::Get(nups, "inputs"), *input, *versions, *version;
    const std::string wrong = "\"inputs\" in \"nup_copy\" has the versions that each .nup of the setup holds, each once, such as {\"game\": [0, 65536]}";
    if (!yyjson_is_obj(inputs) || !yyjson_obj_size(inputs) || yyjson_obj_size(inputs) > 8) return wrong;
    std::set<uint64_t> seen;
    size_t i, n, j, m;
    yyjson_obj_foreach(inputs, i, n, input, versions) {
        if (!yyjson_is_arr(versions) || !yyjson_arr_size(versions) || yyjson_arr_size(versions) > 8) return wrong;
        yyjson_arr_foreach(versions, j, m, version)
            if (!yyjson_is_uint(version) || yyjson_get_uint(version) > UINT32_MAX || !seen.insert(yyjson_get_uint(version)).second) return wrong;
    }
    if (!yyjson_obj_get(inputs, "game")) return wrong;
    return {};
}

// The release's file with its words in other languages.
std::string OfTexts(yyjson_val *texts) {
    if (!texts) return {};
    if (!yyjson_is_obj(texts)) return "\"texts\" is an object with \"name\", \"size\" and \"sha256\", of a file of the release";
    const std::string name = json::Str(texts, "name"), hash = json::Str(texts, "sha256");
    const bool plain = !name.empty() && name.size() <= 200 && name.front() != '.' &&
                       std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '_' || c == '.'; });
    if (!plain || !name.ends_with(".json") || name == "infinity.json") return "\"texts\": \"name\" is a .json file of the release, beside infinity.json";
    if (!IsHash(hash)) return "\"texts\" has no \"sha256\" of its file, in small letters";
    if (!yyjson_is_uint(json::Get(texts, "size")) || !json::U64(texts, "size")) return "\"texts\" has no \"size\" of its file";
    if (json::U64(texts, "size") > kMaxTexts) return "the file of \"texts\" is larger than 2 MB";
    return {};
}

// A value that a choice of the setting sets, in the recomp's own options or Infinity's.
bool Sets(yyjson_val *manifest, const std::string &setting, const std::string &value) {
    if (value.empty()) return false;
    for (const char *in : {"recomp", "options"}) {
        size_t i, n, j, m, k, l;
        yyjson_val *one, *choice, *key, *to;
        yyjson_arr_foreach(json::Get(json::Get(manifest, in), "settings"), i, n, one) {
            if (json::Str(one, "id") != setting) continue;
            yyjson_arr_foreach(json::Get(one, "choices"), j, m, choice)
                yyjson_obj_foreach(json::Get(choice, "set"), k, l, key, to) if (json::Str(to) == value) return true;
        }
    }
    return false;
}

// Values for the game's environment, by their names.
std::string OfEnv(yyjson_val *env) {
    const std::string wrong = "\"other_servers\": \"env\" and \"env_offline\" have names of letters, digits and _, each with a text";
    if (!env) return {};
    if (!yyjson_is_obj(env)) return wrong;
    size_t i, n;
    yyjson_val *key, *value;
    yyjson_obj_foreach(env, i, n, key, value) {
        const std::string name = json::Str(key);
        if (!yyjson_is_str(value) || name.empty() || !std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '_'; })) return wrong;
    }
    return {};
}

// An address the launcher asks or opens: on the web, by a server's name, and nothing in it that would end it.
bool IsWeb(std::string_view url) {
    if (!url.starts_with("https://") || url.size() > 500) return false;
    if (!std::all_of(url.begin(), url.end(), [](char c) { return c > 0x20 && c < 0x7f && c != '"' && c != '\\' && c != '<' && c != '>' && c != '#'; })) return false;
    const std::string_view rest = url.substr(8), at = rest.substr(0, rest.find_first_of("/?")), host = at.substr(0, at.find(':'));
    if (host.size() < at.size()) { // a port
        const std::string_view port = at.substr(host.size() + 1);
        if (port.empty() || port.size() > 5 || !std::all_of(port.begin(), port.end(), [](unsigned char c) { return std::isdigit(c); })) return false;
    }
    if (!std::all_of(host.begin(), host.end(), [](unsigned char c) { return std::isalnum(c) || c == '-' || c == '.'; })) return false;
    // a name, not a computer's number: its last part begins with a letter, and none is empty
    const size_t dot = host.rfind('.');
    return dot != std::string_view::npos && !host.starts_with('.') && host.find("..") == std::string_view::npos && dot + 1 < host.size() &&
           std::isalpha(static_cast<unsigned char>(host[dot + 1]));
}

// A text as it looks at a glance: its letters and digits alone, all small, those that look the same as one of them.
std::string AtAGlance(std::string_view text) {
    std::string out;
    for (const char c : text) {
        const char small = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
        if (small == 'l' || small == '1' || small == '|' || small == '!') out += 'i';
        else if (small == '0') out += 'o';
        else if (std::isalnum(static_cast<unsigned char>(small))) out += small;
    }
    return out;
}

// A server's name, as the player is asked to sign in to it: at most 40 plain signs, which read as they are written, and not as
// Infinity's own (letters of other scripts and invisible signs can look the same).
bool IsServerName(const std::string &name) {
    if (Blank(name) || name.size() > 40 || !std::all_of(name.begin(), name.end(), [](char c) { return c >= 0x20 && c <= 0x7e; })) return false;
    if (name.starts_with(' ') || name.ends_with(' ') || name.find("  ") != std::string::npos) return false;
    return !Has(AtAGlance(name), {AtAGlance("infinity"), AtAGlance("official")});
}

// The sign-in of another server (WebSignIn).
std::string OfSignIn(yyjson_val *in) {
    if (!in) return {};
    const std::string at = "\"sign_in\" in \"other_servers\": ";
    if (!yyjson_is_obj(in)) return at + "it is an object";
    for (const char *key : {"page", "refresh", "ticket"})
        if (!IsWeb(json::Str(in, key))) return at + "\"" + key + "\" is an address on https://, of a server by its name";
    for (const char *key : {"account_page", "sign_out"})
        if (json::Get(in, key) && !IsWeb(json::Str(in, key))) return at + "\"" + key + "\" is an address on https://, of a server by its name";
    const std::string page = json::Str(in, "page"), file = json::Str(in, "ticket_file");
    if (!Has(page, {"{port}"}) || !Has(page, {"{state}"})) return at + "\"page\" has {port} and {state}, which it comes back with";
    if (!Begins(file, {"{install}/", "{data}/"}) || Has(file, {"{json:", "{ini:", "{input:", ":"}) || !file.ends_with(".ticket") || file.ends_with("/.ticket"))
        return at + "\"ticket_file\" is a file in {install}/ or {data}/ whose name ends in .ticket";
    yyjson_val *headers = json::Get(in, "headers"), *key, *value;
    const std::string wrong = at + "\"headers\" are at most 8 texts by their names, and none the launcher sets itself";
    if (headers && (!yyjson_is_obj(headers) || yyjson_obj_size(headers) > 8)) return wrong;
    size_t i, n;
    yyjson_obj_foreach(headers, i, n, key, value) {
        std::string name = json::Str(key);
        const std::string text = json::Str(value);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        if (name.empty() || !std::all_of(name.begin(), name.end(), [](unsigned char c) { return std::isalnum(c) || c == '-'; })) return wrong;
        if (name == "authorization" || name == "host" || name == "cookie" || name == "connection" || name == "accept" || name == "transfer-encoding" || name.starts_with("content-")) return wrong;
        if (text.empty() || !std::all_of(text.begin(), text.end(), [](char c) { return c >= 0x20 && c < 0x7f; })) return wrong;
    }
    return {};
}

// The servers a game plays on besides Infinity's.
std::string OfOtherServers(yyjson_val *manifest) {
    yyjson_val *servers = json::Get(manifest, "other_servers"), *list = json::Get(servers, "list"), *one;
    if (!servers) return {};
    const std::string setting = json::Str(servers, "setting"), infinity = json::Str(servers, "infinity");
    if (setting.empty() || infinity.empty() || !yyjson_is_arr(list) || !yyjson_arr_size(list) || yyjson_arr_size(list) > 8)
        return "\"other_servers\" has the \"setting\" that picks the server, its value for \"infinity\", and a \"list\" of 1 to 8 others";
    if (!Sets(manifest, setting, infinity)) return "\"other_servers\": no setting " + Said(setting) + " has a choice for " + Said(infinity);
    if (json::Get(servers, "since") && Blank(json::Str(servers, "since"))) return "\"since\" in \"other_servers\" is a version";
    std::set<std::string> seen = {infinity};
    size_t i, n;
    yyjson_arr_foreach(list, i, n, one) {
        const std::string value = json::Str(one, "value");
        if (!Sets(manifest, setting, value)) return "\"other_servers\": no setting " + Said(setting) + " has a choice for " + Said(value);
        if (!seen.insert(value).second) return "\"other_servers\": " + Said(value) + " is there twice";
        if (!json::Bool(one, "offline") && !IsServerName(json::Str(one, "name")))
            return "\"other_servers\": each has \"offline\": true, or a \"name\" of at most 40 plain letters, digits and single spaces or signs, without \"Infinity\" or \"official\" or what looks like them";
        for (const char *env : {"env", "env_offline"})
            if (auto wrong = OfEnv(json::Get(one, env)); !wrong.empty()) return wrong;
        if (json::Bool(one, "offline") && json::Get(one, "sign_in")) return "\"other_servers\": one that is offline has no \"sign_in\"";
        if (auto wrong = OfSignIn(json::Get(one, "sign_in")); !wrong.empty()) return wrong;
    }
    return {};
}

} // namespace

bool Shallow(yyjson_val *value) {
    const auto deep = [](auto &&self, yyjson_val *v, int depth) -> bool {
        if (depth > kDeepest) return true;
        size_t i, n;
        yyjson_val *key, *item;
        if (yyjson_is_arr(v)) {
            yyjson_arr_foreach(v, i, n, item) if (self(self, item, depth + 1)) return true;
        } else if (yyjson_is_obj(v)) {
            yyjson_obj_foreach(v, i, n, key, item) if (self(self, item, depth + 1)) return true;
        }
        return false;
    };
    return !deep(deep, value, 0);
}

std::string BrokenRule(yyjson_val *m) {
    if (auto wrong = Walk(m, "", 0); !wrong.empty()) return wrong;
    if (const std::string stage = json::Str(m, "stage"); !stage.empty() && stage != "beta" && stage != "released") return "\"stage\" is \"beta\" or \"released\"";
    if (json::Get(m, "name") && Blank(json::Str(m, "name"))) return "\"name\" is empty";
    if (const std::string repo = json::Str(m, "repo"); !repo.empty() && !IsRepo(repo)) return "\"repo\" is a repository on GitHub, as owner/name";
    if (const std::string channel = json::Str(m, "channel"); json::Get(m, "channel") && channel != "fork" && channel != "official")
        return "\"channel\" is \"fork\", for a build of your own of somebody's recomp, or \"official\"";
    for (const char *key : {"known_repos", "accepted_repos"})
        if (auto wrong = OfRepos(json::Get(m, key), key); !wrong.empty()) return wrong;
    if (auto wrong = OfTexts(json::Get(m, "texts")); !wrong.empty()) return wrong;
    if (auto wrong = OfNups(json::Get(m, "nup_copy")); !wrong.empty()) return wrong;
    if (auto wrong = OfOtherServers(m); !wrong.empty()) return wrong;
    if (yyjson_val *mod = json::Get(m, "mod")) {
        if (!yyjson_is_obj(mod)) return "\"mod\" is not an object";
        if (!ValidPackId(json::Str(mod, "id"))) return "\"id\" in \"mod\" is not a folder's name: at most 40 of a-z, 0-9, - and _";
        if (Blank(json::Str(mod, "name"))) return "\"mod\" has no \"name\"";
        if (!IsRepo(json::Str(mod, "repo"))) return "\"mod\" has no \"repo\": the mod's own repository on GitHub, as owner/name, which its release is from";
        if (auto wrong = OfModsDir(mod, "mods_dir", "mods_dir"); !wrong.empty()) return wrong;
        if (auto wrong = OfWritten(json::Get(mod, "online"), "settings", "settings"); !wrong.empty()) return wrong;
    }
    if (yyjson_val *player = json::Get(m, "player_folder")) {
        for (const char *key : {"file", "key", "folder", "first"})
            if (json::Str(player, key).empty()) return "\"player_folder\" has \"file\", \"key\", \"folder\" and \"first\"";
        if (auto wrong = OfWritten(player, "file", "player_folder"); !wrong.empty()) return wrong;
    }
    if (auto wrong = OfMods(json::Get(m, "mods")); !wrong.empty()) return wrong;
    if (auto wrong = OfWritten(m, "server_file", "server_file"); !wrong.empty()) return wrong;
    size_t i, n;
    yyjson_val *one, *defaults = json::Get(m, "setting_defaults");
    yyjson_arr_foreach(defaults, i, n, one) if (auto wrong = OfWritten(one, "file", "setting_defaults"); !wrong.empty()) return wrong;
    return OfPackages(json::Get(m, "packages"));
}

} // namespace infinity::core::games
