#include "core/games/GameDescriptor.h"

#include <algorithm>
#include <cstdlib>

#include "core/games/JsonRead.h"

namespace infinity::core::games {

using namespace json;

std::string_view PlatformName(Platform p) {
    switch (p) {
    case Platform::WindowsX64: return "windows-x64";
    case Platform::LinuxX64: return "linux-x64";
    case Platform::LinuxArm64: return "linux-arm64";
    }
    return "?";
}

std::optional<Platform> ParsePlatform(std::string_view name) {
    for (const Platform p : {Platform::WindowsX64, Platform::LinuxX64, Platform::LinuxArm64})
        if (PlatformName(p) == name) return p;
    return std::nullopt;
}

std::string ReleaseAsset::Url() const { return "https://github.com/" + repo + "/releases/download/" + tag + "/" + name; }

const Package *InfinityProfile::PackageFor(Platform p) const {
    for (const Package &pkg : packages)
        if (pkg.platform == p) return &pkg;
    return nullptr;
}

std::string InfinityProfile::ModsDir() const {
    if (mods && !mods->dir.empty()) return mods->dir;
    return mod ? mod->mods_dir : ModSpec().mods_dir;
}

namespace {

std::optional<ReleaseAsset> ReadAsset(yyjson_val *v, std::string *error) {
    ReleaseAsset a;
    a.repo = Str(v, "repo");
    a.tag = Str(v, "tag");
    a.name = Str(v, "name");
    a.size = U64(v, "size");
    a.sha256 = Str(v, "sha256");
    a.strip = Str(v, "strip");
    a.needs_avx2 = Bool(v, "avx2", true);
    const std::string kind = Str(v, "kind");
    a.kind = kind == "appimage" || (kind.empty() && a.name.ends_with(".AppImage")) ? AssetKind::AppImage : AssetKind::Archive;
    // every package is pinned: an asset without its size and hash is refused, never fetched unchecked
    if (a.repo.empty() || a.tag.empty() || a.name.empty() || !a.size || a.sha256.size() != 64) {
        if (error) *error = "asset " + a.name + ": repo, tag, name, size and a SHA-256 are required";
        return std::nullopt;
    }
    return a;
}

// ManifestRules.h held it to its shape.
NupCopy ReadNupCopy(yyjson_val *v) {
    NupCopy c;
    c.title_id = std::strtoull(Str(v, "title_id").c_str(), nullptr, 16);
    size_t i, n, j, m;
    yyjson_val *input, *versions, *version;
    yyjson_val *inputs = Get(v, "inputs");
    if (!yyjson_is_obj(inputs)) return c;
    yyjson_obj_foreach(inputs, i, n, input, versions) {
        std::vector<uint32_t> &out = c.inputs[Str(input)];
        yyjson_arr_foreach(versions, j, m, version) out.push_back(static_cast<uint32_t>(yyjson_get_uint(version)));
        std::sort(out.begin(), out.end());
    }
    return c;
}

ModLoading ReadModLoading(yyjson_val *v) {
    ModLoading m;
    m.gamebanana = static_cast<int>(Num(v, "gamebanana"));
    m.markers = Strings(v, "markers");
    m.dir = Str(v, "dir");
    m.hidden = Strings(v, "hidden");
    m.refused_files = Strings(v, "refused_files");
    m.changed_file = Str(v, "changed_file");
    if (yyjson_val *list = Get(v, "list"); yyjson_is_obj(list)) {
        ModListFile &l = m.list;
        l.file = Str(list, "file");
        const std::string style = Str(list, "style");
        l.style = style == "per-mod" ? ModListStyle::PerMod : style == "lines" ? ModListStyle::Lines : style == "json" ? ModListStyle::Json : ModListStyle::Value;
        l.section = Str(list, "section");
        l.key = Str(list, "key");
        const std::string format = Str(list, "format");
        l.toml = format == "toml" || (format.empty() && l.file.ends_with(".toml"));
        l.empty_loads_all = Str(list, "empty") == "all";
        l.none = Str(list, "none");
        if (const std::string enabled = Str(list, "enabled"); !enabled.empty()) l.enabled = enabled;
        l.order = Str(list, "order");
        l.copy = Str(list, "copy");
        l.origin = Map(list, "origin");
        if ((l.style == ModListStyle::Value || l.style == ModListStyle::Json) && l.key.empty()) l.file.clear(); // no key: not a list
    }
    if (yyjson_val *imp = Get(v, "importer"); yyjson_is_obj(imp)) {
        ModImporter i;
        i.program = Strings(imp, "program");
        i.args = Strings(imp, "args");
        i.archive_args = Strings(imp, "archive_args");
        i.folder_args = Strings(imp, "folder_args");
        i.name_args = Strings(imp, "name_args");
        i.variant_args = Strings(imp, "variant_args");
        i.formats = Strings(imp, "formats");
        size_t vi, vn;
        yyjson_val *value;
        yyjson_arr_foreach(Get(imp, "values"), vi, vn, value) {
            ModImporter::Value x{Str(value, "name"), Str(value, "file"), Str(value, "key"), Str(value, "otherwise")};
            if (!x.name.empty()) i.values.push_back(std::move(x));
        }
        if (!i.program.empty()) m.importer = std::move(i);
    }
    return m;
}

std::optional<Connect::Way> ReadWay(yyjson_val *v) {
    if (!yyjson_is_obj(v)) return std::nullopt;
    return Connect::Way{Strings(v, "args"), Map(v, "env"), Str(v, "help")};
}

std::vector<GameTask> ReadTasks(yyjson_val *list) {
    std::vector<GameTask> out;
    size_t i, n, j, m;
    yyjson_val *v, *c;
    yyjson_arr_foreach(list, i, n, v) {
        GameTask t{Str(v, "id"), Str(v, "label"), Str(v, "help"), Strings(v, "program"), Strings(v, "args"), Map(v, "env"), {}};
        yyjson_arr_foreach(Get(v, "choices"), j, m, c) {
            yyjson_val *file = Get(c, "file");
            t.choices.push_back({Str(c, "id"), Str(c, "label"), Strings(c, "args"), yyjson_is_obj(file), Strings(file, "extensions")});
        }
        out.push_back(std::move(t));
    }
    return out;
}

SetupProtocol ParseProtocol(std::string_view name) {
    if (name == "starfox-lines") return SetupProtocol::StarFoxLines;
    if (name == "steps") return SetupProtocol::Steps;
    if (name == "percent-lines") return SetupProtocol::PercentLines;
    return SetupProtocol::RecompLauncher;
}

} // namespace

std::string InfinityProfile::App() const { return mod ? mod->app : app; }

Credit CreditOf(const InfinityProfile &p) {
    Credit credit;
    credit.repo = p.fork && !p.known_repos.empty() ? p.known_repos.front() : p.repo;
    credit.authors = p.credits.empty() ? credit.repo.substr(0, credit.repo.find('/')) : p.credits;
    return credit;
}

std::optional<InfinityProfile> ParseInfinityProfile(std::string_view text, std::string *error) {
    const Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root)) {
        if (error) *error = "not JSON";
        return std::nullopt;
    }
    InfinityProfile p;
    p.id = Str(root, "id");
    p.name = Str(root, "name");
    p.short_name = Str(root, "short_name");
    p.about = Str(root, "about");
    p.credits = Str(root, "credits");
    p.version = Str(root, "version");
    p.server_game = Str(root, "server_game");
    p.folder = Str(root, "folder"), p.recomp = Str(root, "installed_as");
    p.app = Str(root, "app");
    p.held = Bool(root, "held");
    if (const std::string stage = Str(root, "stage"); stage == "beta") p.stage = GameStage::Beta;
    else if (!stage.empty() && stage != "released") p.stage = GameStage::Soon;
    p.tile_seed = Str(root, "tile_seed");
    p.group_icons = Map(root, "group_icons");
    p.text_keys = Strings(root, "text_keys");
    if (yyjson_val *soon = yyjson_obj_get(root, "soon_tabs"); yyjson_is_arr(soon)) {
        size_t i = 0, n = 0;
        yyjson_val *tab = nullptr;
        yyjson_arr_foreach(soon, i, n, tab) {
            if (yyjson_is_obj(tab) && !Str(tab, "id").empty()) p.soon_tabs.push_back({Str(tab, "id"), Str(tab, "icon")});
        }
    }
    p.track_records = Bool(root, "track_records");
    p.mastery = Bool(root, "mastery");
    p.server_file = Str(root, "server_file");
    if (yyjson_val *rooms = Get(root, "rooms"); yyjson_is_obj(rooms)) p.rooms = InfinityProfile::Rooms{Map(rooms, "join"), Str(rooms, "records")};
    if (const std::string sdk = Str(root, "sdk"); !sdk.empty()) {
        p.sdk = sdk == "netplay" ? Sdk::Netplay : Sdk::Infinity;
        if (!p.rooms) p.rooms.emplace();
        p.rooms->join = {{"INFINITY_PLAY", "{room}"}};
    }
    p.reads_copy = Bool(root, "reads_copy");
    p.copy_named_in = Strings(root, "copy_named_in");
    if (const std::string accent = Str(root, "accent"); accent.size() == 7 && accent[0] == '#') {
        char *end = nullptr;
        const unsigned long rgb = std::strtoul(accent.c_str() + 1, &end, 16);
        if (end && !*end) p.accent = 0xFF000000u | static_cast<uint32_t>(rgb);
    }
    p.repo = Str(root, "repo");
    p.accepted_repos = Strings(root, "accepted_repos");
    const std::string channel = Str(root, "channel");
    p.fork = channel == "fork";
    p.fixed = Bool(root, "fixed");
    p.own = Bool(root, "own");
    p.guided = p.own && Bool(root, "guided");
    if (!channel.empty() && !p.fork && channel != "official") {
        if (error) *error = p.id + ": channel is neither official nor fork";
        return std::nullopt;
    }
    p.known_repos = Strings(root, "known_repos");
    p.prepare_args = Strings(root, "prepare_args");
    p.prepare_env = Map(root, "prepare_env");
    p.start_in = Str(root, "start_in");
    p.before_start_args = Strings(root, "before_start_args");
    p.play.args = Strings(Get(root, "play"), "args");
    p.play.env = Map(Get(root, "play"), "env");
    p.front_end.program = Strings(Get(root, "front_end"), "program");
    p.front_end.args = Strings(Get(root, "front_end"), "args");
    p.front_end.env = Map(Get(root, "front_end"), "env");
    p.launch_adapter = Str(root, "launch_adapter");
    if (yyjson_val *servers = Get(root, "other_servers"); yyjson_is_obj(servers)) {
        OtherServers o{Str(servers, "setting"), Str(servers, "infinity"), Str(servers, "since"), {}};
        size_t si, sn;
        yyjson_val *s;
        yyjson_arr_foreach(Get(servers, "list"), si, sn, s) {
            const bool offline = Bool(s, "offline");
            OtherServers::Server one{Str(s, "value"), offline ? "" : Str(s, "name"), offline, Map(s, "env"), Map(s, "env_offline"), std::nullopt};
            if (yyjson_val *in = Get(s, "sign_in"); yyjson_is_obj(in))
                one.sign_in = WebSignIn{Str(in, "page"), Str(in, "account_page"), Str(in, "refresh"), Str(in, "sign_out"), Str(in, "ticket"), Str(in, "ticket_key"), Str(in, "ticket_format"), Str(in, "ticket_file"), Map(in, "headers")};
            o.list.push_back(std::move(one));
        }
        p.other_servers = std::move(o);
    }
    if (yyjson_val *connect = Get(root, "connect"); yyjson_is_obj(connect)) p.connect = Connect{ReadWay(Get(connect, "host")), ReadWay(Get(connect, "join"))};
    p.tasks = ReadTasks(Get(root, "tasks"));
    p.proof = Strings(root, "proof");
    p.version_file = Str(root, "version_file");
    p.protocol = ParseProtocol(Str(root, "protocol"));
    if (yyjson_val *ip = Get(root, "in_place"); yyjson_is_obj(ip)) {
        InPlaceSetup s;
        s.protocol = ParseProtocol(Str(ip, "protocol"));
        s.steps = static_cast<int>(Num(ip, "steps"));
        s.drop_args = Strings(ip, "drop_args");
        s.prepare_args = Strings(ip, "prepare_args");
        s.not_done = Strings(ip, "not_done");
        s.program = Strings(ip, "program");
        s.lead_args = Strings(ip, "lead_args");
        if (yyjson_val *env = Get(ip, "env"); yyjson_is_obj(env)) {
            size_t i, n;
            yyjson_val *k, *v;
            yyjson_obj_foreach(env, i, n, k, v) if (yyjson_is_str(v)) s.env[yyjson_get_str(k)] = yyjson_get_str(v);
        }
        s.disk_bytes = U64(ip, "disk_bytes");
        p.in_place = std::move(s);
    }
    p.disk_bytes = U64(root, "disk_bytes");
    p.memory_bytes = U64(root, "memory_bytes");
    p.setup_minutes = static_cast<int>(Num(root, "setup_minutes"));
    p.update_minutes = static_cast<int>(Num(root, "update_minutes"));
    p.update_rebuilds = Bool(root, "update_rebuilds", true);
    if (p.id.empty() || p.name.empty() || p.repo.empty()) {
        if (error) *error = "id, name and repo are required";
        return std::nullopt;
    }

    yyjson_val *packages = Get(root, "packages");
    size_t i, n;
    yyjson_val *key, *val;
    if (yyjson_is_obj(packages)) {
        yyjson_obj_foreach(packages, i, n, key, val) {
            const auto platform = ParsePlatform(Str(key));
            if (!platform) {
                if (error) *error = "unknown platform " + Str(key);
                return std::nullopt;
            }
            Package pkg;
            pkg.platform = *platform;
            size_t j, m;
            yyjson_val *a;
            yyjson_arr_foreach(val, j, m, a) {
                auto asset = ReadAsset(a, error);
                if (!asset) return std::nullopt;
                pkg.assets.push_back(std::move(*asset));
            }
            p.packages.push_back(std::move(pkg));
        }
    }

    if (yyjson_val *mod = Get(root, "mod"); yyjson_is_obj(mod)) {
        ModSpec m;
        m.id = Str(mod, "id");
        m.name = Str(mod, "name");
        m.version = Str(mod, "version");
        auto asset = ReadAsset(Get(mod, "asset"), error);
        if (!asset || m.id.empty()) return std::nullopt;
        m.asset = std::move(*asset);
        m.app = Str(mod, "app"), m.adopts = Bool(mod, "adopts");
        if (const std::string dir = Str(mod, "mods_dir"); !dir.empty()) m.mods_dir = dir;
        m.launch_args = Strings(mod, "launch_args");
        m.needs_rebuild = Bool(mod, "needs_rebuild");
        if (yyjson_val *online = Get(mod, "online"); yyjson_is_obj(online)) {
            ModSpec::Online o;
            o.settings = Str(online, "settings");
            auto read_key = [&](const char *name, std::string &field) {
                if (yyjson_val *found = Get(online, name); yyjson_is_str(found)) field = Str(found);
            };
            read_key("server_key", o.server_key);
            read_key("identity_key", o.identity_key);
            read_key("beholder_key", o.beholder_key);
            read_key("store_key", o.store_key);
            read_key("name_key", o.name_key);
            read_key("secret_key", o.secret_key);
            read_key("consent_key", o.consent_key);
            read_key("discord_key", o.discord_key);
            if (!o.settings.empty()) m.online = std::move(o);
        }
        p.mod = std::move(m);
    }
    if (yyjson_val *options = Get(root, "online_options"); yyjson_is_obj(options)) {
        RecompManifest m = ReadManifestOptions(options);
        if (!m.settings.empty() && !m.config.empty()) p.online_options = std::move(m);
    }
    if (yyjson_val *options = Get(root, "options"); yyjson_is_obj(options)) p.options = ReadManifestOptions(options);
    if (yyjson_val *binds = Get(root, "key_bindings"); yyjson_is_obj(binds)) p.key_bindings = ReadKeyBindings(binds);
    if (yyjson_val *mods = Get(root, "mods"); yyjson_is_obj(mods)) p.mods = ReadModLoading(mods);
    if (yyjson_val *layouts = Get(root, "layouts"); yyjson_is_arr(layouts)) {
        size_t li, ln;
        yyjson_val *l;
        yyjson_arr_foreach(layouts, li, ln, l) {
            InstallLayout layout{Strings(l, "proof"), Strings(l, "done"), Str(l, "version_file"), Str(l, "data")};
            if (!layout.proof.empty()) p.layouts.push_back(std::move(layout));
        }
    }
    p.data_places = Strings(root, "data_places");
    p.data_env = Str(root, "data_env");
    if (yyjson_val *nsp = Get(root, "nsp_copy"); yyjson_is_obj(nsp)) p.nsp_copy = NspCopy{Str(nsp, "title_id"), Str(nsp, "update")};
    if (yyjson_val *nup = Get(root, "nup_copy"); yyjson_is_obj(nup)) p.nup_copy = ReadNupCopy(nup);
    if (yyjson_val *player = Get(root, "player_folder"); yyjson_is_obj(player)) {
        PlayerFolder f{Str(player, "file"), Str(player, "key"), Str(player, "folder"), Str(player, "first")};
        if (f.file.empty() || f.key.empty() || f.folder.empty() || f.first.empty()) {
            if (error) *error = "player_folder: file, key, folder and first are all needed";
            return std::nullopt;
        }
        p.player_folder = std::move(f);
    }
    if (yyjson_val *defaults = Get(root, "setting_defaults"); yyjson_is_arr(defaults)) {
        size_t di, dn;
        yyjson_val *d;
        yyjson_arr_foreach(defaults, di, dn, d) {
            SettingDefault s{Str(d, "file"), Str(d, "section"), Str(d, "key"), Str(d, "value")};
            if (!s.file.empty() && !s.key.empty()) p.setting_defaults.push_back(std::move(s));
        }
    }
    if (std::find(p.accepted_repos.begin(), p.accepted_repos.end(), p.repo) == p.accepted_repos.end()) p.accepted_repos.push_back(p.repo);
    return p;
}

} // namespace infinity::core::games
