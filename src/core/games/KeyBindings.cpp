#include "core/games/KeyBindings.h"

#include <algorithm>
#include <cctype>

namespace infinity::core::games {

namespace {

constexpr std::string_view kKeys[] = {
    "space",    "tab",      "lshift",    "lctrl",     "up",        "down",    "left",    "right",     "mouse_l", "mouse_r", "mouse_m",
    "mouse_x1", "mouse_x2", "enter",     "backspace", "rshift",    "rctrl",   "lalt",    "capslock",  "insert",  "delete",  "home",
    "end",      "pageup",   "pagedown",  "f2",        "f3",        "f4",      "f5",      "f6",        "f7",      "f9",      "f12",
    "num0",     "num1",     "num2",      "num3",      "num4",      "num5",    "num6",    "num7",      "num8",    "num9",    "num_add",
    "num_sub",  "num_mul",  "num_div",   "num_decimal", "minus",   "equals",  "lbracket", "rbracket", "semicolon", "apostrophe", "comma",
    "period",   "slash",    "backslash", "grave"};
constexpr std::string_view kPads[] = {"south", "east", "west", "north", "lstick", "rstick", "l", "r", "start", "back",
                                      "dpad_left", "dpad_up", "dpad_right", "dpad_down", "zl", "zr"};

std::string Clean(std::string_view s) {
    const auto first = s.find_first_not_of(" \t\r"), last = s.find_last_not_of(" \t\r");
    std::string out(first == std::string_view::npos ? std::string_view() : s.substr(first, last - first + 1));
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

bool Has(const std::vector<std::string> &list, const std::string &name) { return std::find(list.begin(), list.end(), name) != list.end(); }

// The same names in any order: a page adds at the end, a line lists them its own way.
bool Same(std::vector<std::string> a, std::vector<std::string> b) {
    std::sort(a.begin(), a.end()), std::sort(b.begin(), b.end());
    return a == b;
}

} // namespace

bool IsKeyName(std::string_view name) {
    if (name.size() == 1) return (name[0] >= 'a' && name[0] <= 'z') || (name[0] >= '0' && name[0] <= '9');
    return std::find(std::begin(kKeys), std::end(kKeys), name) != std::end(kKeys);
}

bool IsPadName(std::string_view name) { return std::find(std::begin(kPads), std::end(kPads), name) != std::end(kPads); }

KeyBindings::KeyBindings(const RecompManifest &manifest) {
    for (const ManifestSetting &s : manifest.settings) {
        if (!s.bind) continue;
        Action a;
        a.setting = &s;
        ToDefaults(a);
        actions_.push_back(std::move(a));
    }
}

KeyBindings::Action *KeyBindings::Find(std::string_view id) {
    for (Action &a : actions_)
        if (a.setting->id == id) return &a;
    return nullptr;
}

const KeyBindings::Action *KeyBindings::Find(std::string_view id) const { return const_cast<KeyBindings *>(this)->Find(id); }

void KeyBindings::ToDefaults(Action &a) {
    a.keys = a.Bind().keys;
    a.pads = a.Bind().pads;
}

void KeyBindings::Reset() {
    for (Action &a : actions_) ToDefaults(a);
}

const std::vector<std::string> &KeyBindings::Keys(std::string_view id) const {
    static const std::vector<std::string> none;
    const Action *a = Find(id);
    return a ? a->keys : none;
}

const std::vector<std::string> &KeyBindings::Pads(std::string_view id, PadLayout layout) const {
    static const std::vector<std::string> none;
    const Action *a = Find(id);
    return a ? a->pads[static_cast<std::size_t>(layout)] : none;
}

void KeyBindings::Read(std::string_view id, std::string_view line) {
    Action *a = Find(id);
    if (!a) return;
    std::vector<std::string> keys, pads;
    bool none = false, default_keys = false, default_pads = false;
    for (std::size_t at = 0; at <= line.size();) {
        const std::size_t end = std::min(line.find(',', at), line.size());
        const std::string entry = Clean(line.substr(at, end - at));
        at = end + 1;
        const std::string name = entry.size() > 4 ? Clean(std::string_view(entry).substr(4)) : std::string();
        if (entry == "none") none = true;
        else if (entry.starts_with("key:")) {
            if (name == "default") default_keys = true;
            else if (IsKeyName(name)) keys.push_back(name);
        } else if (entry.starts_with("pad:") && a->Bind().pad) {
            if (name == "default") default_pads = true;
            else if (IsPadName(name)) pads.push_back(name);
        }
    }
    if (!none && !default_keys && !default_pads && keys.empty() && pads.empty()) return;
    a->keys = default_keys ? a->Bind().keys : std::vector<std::string>{};
    a->keys.insert(a->keys.end(), keys.begin(), keys.end());
    for (std::size_t l = 0; l < kLayouts; ++l) { // a line names physical buttons: the same in both layouts
        a->pads[l] = default_pads ? a->Bind().pads[l] : std::vector<std::string>{};
        a->pads[l].insert(a->pads[l].end(), pads.begin(), pads.end());
    }
}

std::string KeyBindings::Line(std::string_view id) const {
    const Action *a = Find(id);
    if (!a) return {};
    const bool keys = Same(a->keys, a->Bind().keys);
    bool pads = true;
    for (std::size_t l = 0; l < kLayouts; ++l) pads = pads && Same(a->pads[l], a->Bind().pads[l]);
    if (keys && pads) return {};
    std::string out;
    const auto put = [&](const std::string &entry) { out += (out.empty() ? "" : ", ") + entry; };
    if (keys) put("key:default");
    else
        for (const std::string &k : a->keys) put("key:" + k);
    if (pads && a->Bind().pad) put("pad:default");
    else if (!pads)
        for (const std::string &p : a->pads[0]) put("pad:" + p);
    return out.empty() ? "none" : out;
}

std::string KeyBindings::SetKey(std::string_view id, std::size_t slot, const std::string &key) {
    Action *a = Find(id);
    if (!a) return {};
    if (key.empty()) {
        if (slot < a->keys.size()) a->keys.erase(a->keys.begin() + static_cast<std::ptrdiff_t>(slot));
        return {};
    }
    if (!IsKeyName(key) || Has(a->Bind().refuses, key)) return {};
    std::string lost;
    for (Action &other : actions_)
        if (&other != a && std::erase(other.keys, key)) lost = other.setting->id;
    std::erase(a->keys, key); // once in this action's own keys too
    if (slot < a->keys.size()) a->keys[slot] = key;
    else a->keys.push_back(key);
    return lost;
}

bool KeyBindings::PadsAtDefaults(std::size_t layout) const {
    return std::all_of(actions_.begin(), actions_.end(), [&](const Action &a) { return Same(a.pads[layout], a.Bind().pads[layout]); });
}

std::string KeyBindings::SetPad(std::string_view id, PadLayout in_use, const std::string &pad) {
    Action *a = Find(id);
    if (!a || !a->Bind().pad || (!pad.empty() && !IsPadName(pad))) return {};
    const std::size_t layout = static_cast<std::size_t>(in_use);
    Action *other = nullptr;
    if (!pad.empty())
        for (Action &b : actions_)
            if (&b != a && Has(b.pads[layout], pad)) other = &b;
    if (other) { // it gives up the button and takes this action's old one
        std::erase(other->pads[layout], pad);
        if (const auto &mine = a->pads[layout]; !mine.empty() && mine.front() != pad) other->pads[layout].push_back(mine.front());
    }
    a->pads[layout] = pad.empty() ? std::vector<std::string>{} : std::vector<std::string>{pad};
    if (PadsAtDefaults(layout)) { // put back as it was: the layout moves its buttons again
        for (Action &b : actions_) b.pads = b.Bind().pads;
    } else {
        for (Action &b : actions_) // the buttons the layout moves, and the ones just changed, are physical from now on
            if (&b == a || &b == other || !Same(b.Bind().pads[0], b.Bind().pads[1])) b.pads[1 - layout] = b.pads[layout];
    }
    return other ? other->setting->id : std::string();
}

} // namespace infinity::core::games
