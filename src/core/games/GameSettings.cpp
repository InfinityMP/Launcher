#include "core/games/GameSettings.h"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <system_error>

#include "core/games/Placeholders.h"
#include "core/platform/Paths.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
using config::IniFile;

namespace {

// A manifest may write a TOML value with its quotes; one read from the file has none.
std::string_view Bare(std::string_view v) { return v.size() > 1 && v.front() == '"' && v.back() == '"' ? v.substr(1, v.size() - 2) : v; }

bool SameValue(std::string_view a, std::string_view b) {
    a = Bare(a), b = Bare(b);
    return a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
               return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
           });
}

std::optional<double> Number(const std::string &text) {
    double v = 0;
    const char *b = text.data(), *e = b + text.size();
    while (b < e && *b == ' ') ++b;
    const auto r = std::from_chars(b, e, v);
    if (r.ec != std::errc()) return std::nullopt;
    return v;
}

// printf style, as the manifest says ("%g", "%.2f", "%d")
std::string FormatNumber(const std::string &format, double v) {
    char out[64];
    const bool integer = format.find('d') != std::string::npos || format.find('i') != std::string::npos;
    if (integer) std::snprintf(out, sizeof out, format.c_str(), static_cast<int>(v < 0 ? v - 0.5 : v + 0.5));
    else std::snprintf(out, sizeof out, format.c_str(), v);
    return out;
}

// The config's file: the first candidate that exists, else the first.
fs::path ConfigFile(const ManifestConfig &c, const Placeholders &places) {
    std::error_code ec;
    for (const std::string &f : c.files)
        if (fs::exists(places.Path(f), ec)) return places.Path(f);
    return c.files.empty() ? fs::path() : places.Path(c.files.front());
}

std::string IniKey(const std::string &key) { return SplitKey(key).second; }

// The configs Infinity edits: ini files, and flat TOML ones (json: not used by Infinity's games yet).
std::optional<IniFile::Syntax> SyntaxOf(const ManifestConfig &c) {
    if (c.format == "ini") return IniFile::Syntax::Ini;
    if (c.format == "toml") return IniFile::Syntax::Toml;
    if (c.format == "word") return IniFile::Syntax::Word;
    return std::nullopt;
}

} // namespace

std::pair<std::string, std::string> SplitKey(const std::string &key) {
    const auto slash = key.rfind('/');
    if (slash == std::string::npos) return {{}, key};
    return {key.substr(0, slash), key.substr(slash + 1)};
}

std::optional<GameSettings> GameSettings::Load(const InstallFacts &facts, std::string *error) {
    return Load(facts.Manifest(), facts.Places(), facts.game ? facts.game->infinity.text_keys : std::vector<std::string>{}, error);
}

std::optional<GameSettings> GameSettings::Load(const RecompManifest &options, const Placeholders &places,
                                               std::vector<std::string> text_keys, std::string *error) {
    GameSettings s;
    s.manifest_ = &options;
    s.text_keys_ = std::move(text_keys);
    for (const ManifestConfig &c : s.manifest_->config) {
        const auto syntax = SyntaxOf(c);
        if (!syntax) continue;
        Config cfg;
        cfg.spec = &c;
        cfg.file = ConfigFile(c, places);
        std::error_code ec;
        cfg.existed = fs::exists(cfg.file, ec);
        auto ini = IniFile::Load(cfg.file, {}, *syntax);
        if (!ini) {
            if (error) *error = "cannot read " + platform::ToUtf8(cfg.file);
            return std::nullopt;
        }
        cfg.ini = std::move(*ini);
        if (!cfg.existed)
            for (const auto &[k, v] : c.created) cfg.ini.Set(IniKey(k), v, SplitKey(k).first);
        s.configs_.push_back(std::move(cfg));
    }
    if (!s.configs_.empty()) s.file_ = s.configs_.front().file;
    s.bindings_ = KeyBindings(options);
    for (const ManifestSetting &m : options.settings)
        if (m.bind) s.bindings_.Read(m.id, s.Value(m, m.bind->key).value_or(""));
    return s;
}

const GameSettings::Config *GameSettings::ConfigFor(const ManifestSetting &s) const {
    for (const Config &c : configs_)
        if (c.spec->id == s.in) return &c;
    return nullptr;
}

GameSettings::Config *GameSettings::ConfigFor(const ManifestSetting &s) {
    return const_cast<Config *>(static_cast<const GameSettings *>(this)->ConfigFor(s));
}

const ManifestSetting *GameSettings::Find(const std::string &id) const {
    for (const ManifestSetting &s : manifest_->settings)
        if (s.id == id) return &s;
    return nullptr;
}

std::optional<std::string> GameSettings::Value(const ManifestSetting &s, const std::string &key) const {
    if (const Config *c = ConfigFor(s))
        if (auto v = c->ini.Get(IniKey(key))) return v;
    if (const auto it = s.defaults.find(key); it != s.defaults.end()) return it->second;
    return std::nullopt;
}

std::optional<std::string> GameSettings::Value(const std::string &key) const {
    for (const ManifestSetting &s : manifest_->settings) {
        const bool names = s.defaults.contains(key) || std::any_of(s.choices.begin(), s.choices.end(), [&](const ManifestChoice &c) {
                               return c.set.contains(key);
                           }) || (s.slider && s.slider->key == key) || (s.device && s.device->key == key);
        if (names) return Value(s, key);
    }
    for (const Config &c : configs_)
        if (auto v = c.ini.Get(IniKey(key))) return v;
    return std::nullopt;
}

std::vector<ManifestGroup> GameSettings::Groups() const {
    std::vector<ManifestGroup> out;
    const std::vector<SettingView> views = Views();
    auto used = [&](const std::string &name) {
        return std::any_of(views.begin(), views.end(), [&](const SettingView &v) { return v.setting->group == name; });
    };
    auto listed = [&](const std::string &name) {
        return std::any_of(out.begin(), out.end(), [&](const ManifestGroup &g) { return g.name == name; });
    };
    if (used("")) out.push_back({"", ""});
    for (const ManifestGroup &g : manifest_->groups)
        if (!g.name.empty() && used(g.name) && !listed(g.name)) out.push_back(g);
    for (const SettingView &v : views)
        if (!listed(v.setting->group)) out.push_back({v.setting->group, ""});
    return out;
}
std::vector<SettingView> GameSettings::Views() const {
    std::vector<SettingView> out;
    for (const ManifestSetting &s : manifest_->settings) {
        if (s.in == "args" || !ConfigFor(s)) continue; // arguments: not used by Infinity's games yet
        SettingView v;
        v.setting = &s;
        for (const auto &[key, want] : s.when) {
            const auto have = Value(key);
            if (!have || !SameValue(*have, want)) v.enabled = false;
        }
        if (s.slider) {
            const auto raw = Value(s, s.slider->key);
            v.raw = raw.value_or("");
            v.number = raw ? Number(*raw) : std::nullopt;
            const auto def = s.defaults.find(s.slider->key);
            v.changed = raw && def != s.defaults.end() && !SameValue(*raw, def->second);
        } else if (s.bind) {
            v.changed = !bindings_.Line(s.id).empty();
        } else if (s.device) {
            v.raw = Value(s, s.device->key).value_or("");
            v.changed = !v.raw.empty();
        } else {
            for (size_t i = 0; i < s.choices.size(); ++i) {
                const Values &set = s.choices[i].set;
                const bool match = !set.empty() && std::all_of(set.begin(), set.end(), [&](const auto &kv) {
                    const auto have = Value(s, kv.first);
                    return have && SameValue(*have, kv.second);
                });
                if (match) {
                    v.choice = static_cast<int>(i);
                    break;
                }
            }
            if (v.choice >= 0)
                for (const auto &[k, val] : s.choices[static_cast<size_t>(v.choice)].set)
                    if (const auto d = s.defaults.find(k); d != s.defaults.end() && !SameValue(d->second, val)) v.changed = true;
        }
        out.push_back(std::move(v));
    }
    return out;
}

void GameSettings::Write(const ManifestSetting &s, const std::string &key, const std::string &value) {
    Config *c = ConfigFor(s);
    if (!c) return;
    const auto [section, name] = SplitKey(key);
    if (const auto have = c->ini.Get(name); have && *have == value) return;
    const bool text = std::find(text_keys_.begin(), text_keys_.end(), name) != text_keys_.end();
    c->ini.Set(name, value, section, text);
    c->dirty = dirty_ = true;
}

void GameSettings::Remove(const ManifestSetting &s, const std::string &key) {
    Config *c = ConfigFor(s);
    if (!c || !c->ini.Get(IniKey(key))) return;
    c->ini.Remove(IniKey(key));
    c->dirty = dirty_ = true;
}

// Only the lines of the actions an edit changes are written: one the game's own page wrote stays as it wrote it.
std::string GameSettings::EditBindings(const std::function<std::string(KeyBindings &)> &edit) {
    const KeyBindings before = bindings_;
    const std::string lost = edit(bindings_);
    for (const ManifestSetting &s : manifest_->settings) {
        if (!s.bind) continue;
        const std::string line = bindings_.Line(s.id);
        if (line == before.Line(s.id)) continue;
        if (line.empty()) Remove(s, s.bind->key);
        else Write(s, s.bind->key, line);
    }
    return lost;
}

std::string GameSettings::BindKey(const std::string &setting_id, size_t slot, const std::string &key) {
    return EditBindings([&](KeyBindings &b) { return b.SetKey(setting_id, slot, key); });
}

std::string GameSettings::BindPad(const std::string &setting_id, PadLayout layout, const std::string &pad) {
    return EditBindings([&](KeyBindings &b) { return b.SetPad(setting_id, layout, pad); });
}

void GameSettings::ResetBindings() {
    bindings_.Reset();
    for (const ManifestSetting &s : manifest_->settings)
        if (s.bind) Remove(s, s.bind->key);
}

PadLayout GameSettings::LayoutInUse(PadLayout controllers) const {
    const std::string named = manifest_->pad_layout_key.empty() ? "" : Value(manifest_->pad_layout_key).value_or("");
    if (SameValue(named, "nintendo")) return PadLayout::EastAccepts;
    if (SameValue(named, "xbox")) return PadLayout::SouthAccepts;
    return controllers;
}

void GameSettings::Choose(const std::string &setting_id, int choice) {
    const ManifestSetting *s = Find(setting_id);
    if (!s || choice < 0 || static_cast<size_t>(choice) >= s->choices.size()) return;
    for (const auto &[k, v] : s->choices[static_cast<size_t>(choice)].set) Write(*s, k, v);
}

void GameSettings::Slide(const std::string &setting_id, double value) {
    const ManifestSetting *s = Find(setting_id);
    if (!s || !s->slider) return;
    value = std::clamp(value, s->slider->min, s->slider->max);
    Write(*s, s->slider->key, FormatNumber(s->slider->format, value));
}

void GameSettings::PickDevice(const std::string &setting_id, const std::string &device_id) {
    const ManifestSetting *s = Find(setting_id);
    Config *c = s && s->device ? ConfigFor(*s) : nullptr;
    if (!c) return;
    if (!device_id.empty()) Write(*s, s->device->key, device_id);
    else Remove(*s, s->device->key); // the default: no key, as the mod writes it
}

void GameSettings::Reset(const std::string &setting_id) {
    const ManifestSetting *s = Find(setting_id);
    Config *c = s ? ConfigFor(*s) : nullptr;
    if (!c) return;
    std::vector<std::string> keys;
    if (s->slider) keys.push_back(s->slider->key);
    if (s->device) keys.push_back(s->device->key);
    for (const ManifestChoice &ch : s->choices)
        for (const auto &kv : ch.set) keys.push_back(kv.first);
    for (const std::string &k : keys) {
        if (const auto d = s->defaults.find(k); d != s->defaults.end()) Write(*s, k, d->second);
        else Remove(*s, k);
    }
}

bool GameSettings::Save(std::string *error) {
    for (Config &c : configs_) {
        if (!c.dirty) continue;
        std::error_code ec;
        fs::create_directories(c.file.parent_path(), ec);
        if (!c.ini.Save(c.file)) {
            if (error) *error = "cannot write " + platform::ToUtf8(c.file);
            return false;
        }
        c.dirty = false;
        c.existed = true;
    }
    dirty_ = false;
    return true;
}

bool HasSettings(const RecompManifest &manifest) {
    return std::any_of(manifest.settings.begin(), manifest.settings.end(), [&](const ManifestSetting &s) {
        return std::any_of(manifest.config.begin(), manifest.config.end(), [&](const ManifestConfig &c) { return c.id == s.in && SyntaxOf(c); });
    });
}

bool ApplyConfigRules(const InstallFacts &facts, std::string *error) {
    const Placeholders places = facts.Places();
    for (const ManifestConfig &c : facts.Manifest().config) {
        const auto syntax = SyntaxOf(c);
        if (!syntax) continue;
        const fs::path file = ConfigFile(c, places);
        std::error_code ec;
        const bool existed = fs::exists(file, ec);
        auto ini = IniFile::Load(file, {}, *syntax);
        if (!ini) {
            if (error) *error = "cannot read " + platform::ToUtf8(file);
            return false;
        }
        const std::string before = ini->Text();
        if (!existed)
            for (const auto &[k, v] : c.created) ini->Set(IniKey(k), v, SplitKey(k).first);
        for (const auto &[k, v] : c.ensure)
            if (!ini->Get(IniKey(k))) ini->Set(IniKey(k), v, SplitKey(k).first);
        for (const auto &[k, v] : c.always) ini->Set(IniKey(k), v, SplitKey(k).first);
        const auto copy = facts.given.find("game");
        const bool tells = !c.game_path.empty() && copy != facts.given.end();
        if (tells) ini->Set(IniKey(c.game_path), platform::ToUtf8(copy->second), SplitKey(c.game_path).first, true);
        if (existed && ini->Text() == before) continue;
        if (!existed && c.created.empty() && c.ensure.empty() && c.always.empty() && !tells) continue; // nothing to write: the recomp makes it
        fs::create_directories(file.parent_path(), ec);
        if (!ini->Save(file)) {
            if (error) *error = "cannot write " + platform::ToUtf8(file);
            return false;
        }
    }
    return true;
}

} // namespace infinity::core::games
