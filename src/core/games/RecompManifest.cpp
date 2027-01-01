#include "core/games/RecompManifest.h"

#include <algorithm>

#include "core/games/JsonRead.h"

namespace infinity::core::games {

using namespace json;

namespace {

ManifestCommand ReadCommand(yyjson_val *v) {
    ManifestCommand c;
    c.program = Strings(v, "program");
    c.args = Strings(v, "args");
    c.env = Map(v, "env");
    return c;
}

ManifestInput ReadInput(yyjson_val *v) {
    ManifestInput in;
    in.id = Str(v, "id");
    in.label = Str(v, "label");
    in.help = Str(v, "help");
    if (const std::string role = Str(v, "role"); !role.empty()) in.role = role;
    in.optional = Bool(v, "optional");
    size_t i, n;
    yyjson_val *f;
    yyjson_val *formats = Get(v, "formats");
    if (yyjson_is_arr(formats)) {
        yyjson_arr_foreach(formats, i, n, f) {
            const std::string type = Str(f, "type");
            if (type == "folder") in.folder = true;
            if (type != "file") continue;
            in.file = true;
            for (const std::string &ext : Strings(f, "extensions")) in.extensions.push_back(ext);
        }
    }
    // With no formats (the console's keys, NVIDIA's DLL) it is a file; only the player's copy can then be a folder.
    if (!in.file && !in.folder && in.id != "game") in.file = true;
    if (in.file && in.extensions.empty() && in.role == "key") in.extensions = {"keys"};
    in.check_file = Str(Get(v, "check"), "file");
    in.shared = Str(v, "shared");
    return in;
}

ManifestOption ReadOption(yyjson_val *v) {
    ManifestOption o;
    o.id = Str(v, "id"), o.label = Str(v, "label"), o.note = Str(v, "note");
    o.args = Strings(v, "args"), o.os = Strings(v, "os");
    if (yyjson_val *license = Get(v, "license"); yyjson_is_obj(license)) o.license = Str(license, "name"), o.license_url = Str(license, "url");
    o.on = o.license.empty() && Bool(v, "default", true);
    o.required = Bool(v, "required");
    return o;
}

ManifestSetting ReadSetting(yyjson_val *v) {
    ManifestSetting s;
    s.id = Str(v, "id");
    s.label = Str(v, "label");
    s.help = Str(v, "help");
    if (const std::string in = Str(v, "in"); !in.empty()) s.in = in;
    s.defaults = Map(v, "defaults");
    s.when = Map(v, "when");
    s.group = Str(v, "group");
    s.advanced = Bool(v, "advanced");
    size_t i, n;
    yyjson_val *c;
    yyjson_val *choices = Get(v, "choices");
    if (yyjson_is_arr(choices)) {
        yyjson_arr_foreach(choices, i, n, c) s.choices.push_back({Str(c, "label"), Map(c, "set"), Strings(c, "args")});
    }
    if (yyjson_val *slider = Get(v, "slider"); yyjson_is_obj(slider)) {
        ManifestSlider sl;
        sl.key = Str(slider, "key");
        sl.min = Num(slider, "min");
        sl.max = Num(slider, "max", 100);
        sl.step = Num(slider, "step");
        if (const std::string f = Str(slider, "format"); !f.empty()) sl.format = f;
        s.slider = sl;
    }
    if (yyjson_val *device = Get(v, "device"); yyjson_is_obj(device)) {
        ManifestDevice d{Str(device, "kind"), Str(device, "key"), Str(device, "volume"), Str(device, "mirror")};
        if (!d.kind.empty() && !d.key.empty()) s.device = std::move(d);
    }
    return s;
}

// config, settings and groups: the options of a manifest, wherever they are written
void ReadOptions(yyjson_val *root, RecompManifest &m) {
    size_t i, n;
    yyjson_val *item;
    if (yyjson_val *config = Get(root, "config"); yyjson_is_arr(config)) {
        yyjson_arr_foreach(config, i, n, item) {
            ManifestConfig c;
            if (const std::string id = Str(item, "id"); !id.empty()) c.id = id;
            c.format = Str(item, "format");
            c.files = Places(Get(item, "file"));
            c.game_path = Str(item, "game_path");
            c.ensure = Map(item, "ensure");
            c.always = Map(item, "always");
            c.created = Map(item, "new");
            m.config.push_back(std::move(c));
        }
    }
    if (yyjson_val *settings = Get(root, "settings"); yyjson_is_arr(settings)) {
        yyjson_arr_foreach(settings, i, n, item) m.settings.push_back(ReadSetting(item));
    }
    if (yyjson_val *groups = Get(root, "groups"); yyjson_is_arr(groups)) {
        // "name" and "icon": what Infinity wrote before it kept to the schema (still in players' folders)
        yyjson_arr_foreach(groups, i, n, item) {
            const std::string id = Str(item, "id");
            m.groups.push_back({id.empty() ? Str(item, "name") : id, Str(item, "icon"), Bool(item, "advanced")});
        }
    }
}

} // namespace

RecompManifest ReadManifestOptions(yyjson_val *object) {
    RecompManifest m;
    ReadOptions(object, m);
    return m;
}

RecompManifest ReadKeyBindings(yyjson_val *object) {
    RecompManifest m;
    const std::string group = Str(object, "group"), in = Str(object, "in"), prefix = Str(object, "prefix");
    m.groups.push_back({group, Str(object, "icon"), false});
    m.pad_layout_key = Str(object, "layout_key");
    size_t si, sn, ai, an;
    yyjson_val *section, *action;
    yyjson_arr_foreach(Get(object, "sections"), si, sn, section) {
        yyjson_arr_foreach(Get(section, "actions"), ai, an, action) {
            ManifestSetting s;
            s.id = Str(action, "id"), s.label = Str(action, "label"), s.help = Str(action, "help");
            s.group = group;
            if (!in.empty()) s.in = in;
            ManifestBind b;
            b.key = prefix + s.id;
            b.section = Str(section, "name");
            b.keys = Strings(action, "keys");
            b.stick = Str(action, "stick");
            b.refuses = Strings(action, "refuses");
            b.pad = yyjson_is_arr(Get(action, "pad")); // [] none by default, [x] in both layouts, [x, y] by layout
            const std::vector<std::string> pads = Strings(action, "pad");
            if (!pads.empty()) b.pads = {std::vector<std::string>{pads.front()}, std::vector<std::string>{pads.back()}};
            s.bind = std::move(b);
            m.settings.push_back(std::move(s));
        }
    }
    return m;
}

void AddOptions(RecompManifest &manifest, const RecompManifest &options) {
    // after the category the recomp has for its controls, where a player looks for them; else the last one
    const auto controls = std::find_if(manifest.groups.begin(), manifest.groups.end(), [](const ManifestGroup &g) { return g.name == "Controls"; });
    manifest.groups.insert(controls == manifest.groups.end() ? controls : controls + 1, options.groups.begin(), options.groups.end());
    manifest.settings.insert(manifest.settings.end(), options.settings.begin(), options.settings.end());
    manifest.config.insert(manifest.config.end(), options.config.begin(), options.config.end());
    if (!options.pad_layout_key.empty()) manifest.pad_layout_key = options.pad_layout_key;
}

bool ManifestOption::For(std::string_view system) const { return os.empty() || std::find(os.begin(), os.end(), system) != os.end(); }

bool Fits(const ManifestInput &input, const std::filesystem::path &path) {
    std::error_code ec;
    if (path.empty()) return false;
    return (input.file && std::filesystem::is_regular_file(path, ec)) || (input.folder && std::filesystem::is_directory(path, ec));
}

const ManifestInput *MissingInput(const RecompManifest &manifest, const InputPaths &given) {
    for (const ManifestInput &in : manifest.inputs) {
        if (in.id == "game") continue;
        const auto it = given.find(in.id);
        if (it == given.end() ? !in.optional : !Fits(in, it->second)) return &in;
    }
    return nullptr;
}

std::vector<std::string> InputsNamed(std::string_view text) {
    constexpr std::string_view kOpen = "{input:";
    std::vector<std::string> ids;
    for (size_t at = text.find(kOpen); at != std::string_view::npos; at = text.find(kOpen, at + 1)) {
        const size_t end = text.find('}', at);
        if (end == std::string_view::npos) break;
        ids.emplace_back(text.substr(at + kOpen.size(), end - at - kOpen.size()));
    }
    return ids;
}

std::vector<const ManifestInput *> InputsReadAtStart(const RecompManifest &manifest) {
    std::vector<std::string> ids;
    const auto add = [&](const std::string &text) {
        for (std::string &id : InputsNamed(text)) ids.push_back(std::move(id));
    };
    for (const std::string &arg : manifest.start.args) add(arg);
    for (const auto &[name, value] : manifest.start.env) add(value);
    for (const ManifestConfig &c : manifest.config)
        if (!c.game_path.empty()) ids.push_back("game");
    std::vector<const ManifestInput *> out;
    for (const ManifestInput &in : manifest.inputs)
        if (std::find(ids.begin(), ids.end(), in.id) != ids.end()) out.push_back(&in);
    return out;
}

const ManifestInput *RecompManifest::Input(std::string_view id) const {
    for (const ManifestInput &in : inputs)
        if (in.id == id) return &in;
    return nullptr;
}

const ManifestConfig *RecompManifest::Config(std::string_view id) const {
    for (const ManifestConfig &c : config)
        if (c.id == id) return &c;
    return nullptr;
}

std::optional<RecompManifest> ParseRecompManifest(std::string_view text, std::string *error) {
    const Doc doc(text);
    yyjson_val *root = doc.Root();
    if (!yyjson_is_obj(root)) {
        if (error) *error = "not JSON";
        return std::nullopt;
    }
    if (Num(root, "format") != 1) {
        if (error) *error = "not a format 1 recomplauncher.json";
        return std::nullopt;
    }
    RecompManifest m;
    m.name = Str(root, "name");
    m.repo = Str(root, "repo");
    size_t i, n;
    yyjson_val *item;
    if (yyjson_val *inputs = Get(root, "inputs"); yyjson_is_arr(inputs)) {
        yyjson_arr_foreach(inputs, i, n, item) m.inputs.push_back(ReadInput(item));
    }
    m.start = ReadCommand(Get(root, "start"));
    if (yyjson_val *p = Get(root, "prepare"); yyjson_is_obj(p)) {
        ManifestPrepare prepare;
        static_cast<ManifestCommand &>(prepare) = ReadCommand(p);
        prepare.label = Str(p, "label");
        prepare.done = Strings(p, "done");
        prepare.keeps_copy = Bool(p, "keeps_copy");
        if (yyjson_val *options = Get(p, "options"); yyjson_is_arr(options)) {
            yyjson_arr_foreach(options, i, n, item) prepare.options.push_back(ReadOption(item));
        }
        m.prepare = prepare;
    }
    ReadOptions(root, m);
    if (yyjson_val *folders = Get(root, "folders"); yyjson_is_obj(folders)) {
        yyjson_val *key, *val;
        yyjson_obj_foreach(folders, i, n, key, val) m.folders[Str(key)] = Places(val);
    }
    if (yyjson_val *actions = Get(root, "actions"); yyjson_is_arr(actions)) {
        yyjson_arr_foreach(actions, i, n, item)
            if (ManifestAction a{Str(item, "id"), Str(item, "label"), Str(item, "open")}; !a.id.empty() && m.folders.contains(a.open)) m.actions.push_back(std::move(a));
    }
    m.exit_codes = Map(root, "exit_codes");
    m.saves = Places(Get(root, "saves"));
    if (!m.start.program.size()) {
        if (error) *error = "no start.program";
        return std::nullopt;
    }
    return m;
}

void AdoptSettings(RecompManifest &own, const RecompManifest &ours) {
    if (ours.settings.empty()) return;
    own.settings = ours.settings;
    own.groups = ours.groups;
    own.pad_layout_key = ours.pad_layout_key;
    for (const ManifestConfig &c : ours.config)
        if (!own.Config(c.id)) own.config.push_back(c);
}
void GiveGroupIcons(RecompManifest &manifest, const std::map<std::string, std::string> &icons) {
    for (ManifestGroup &g : manifest.groups)
        if (const auto it = icons.find(g.name); g.icon.empty() && it != icons.end()) g.icon = it->second;
}
} // namespace infinity::core::games
