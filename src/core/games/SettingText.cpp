#include "core/games/SettingText.h"

#include <algorithm>
#include <array>
#include <cctype>

namespace infinity::core::games {

namespace {

// Words a choice keeps in every language (mirrors KEPT_WORDS in data/games/tools/game_texts.py).
constexpr std::array<std::string_view, 14> kKeptWords = {"fps",  "nits",     "Mbps",  "Vulkan", "OpenGL", "Direct", "Xbox",
                                                         "PlayStation", "Nintendo", "Intel", "XInput", "Recomp", "VSync", "PsychoV"};

bool IsAsciiLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

std::string LowerTrimmed(std::string_view s) {
    const auto first = s.find_first_not_of(" \t"), last = s.find_last_not_of(" \t");
    std::string out(first == std::string_view::npos ? std::string_view{} : s.substr(first, last - first + 1));
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return out;
}

// "Off" or "On": the launcher's word for it, else nothing.
const char *SwitchKey(std::string_view label) {
    const std::string w = LowerTrimmed(label);
    if (w == "off") return "settings.off";
    if (w == "on") return "settings.on";
    return nullptr;
}

bool Says(std::string_view word) {
    if (word.size() < 2) return false;
    bool lower = false;
    for (const char c : word) {
        if (static_cast<unsigned char>(c) >= 0x80) return false; // touches another script or sign: kept as written
        lower = lower || (c >= 'a' && c <= 'z');
    }
    return lower && std::find(kKeptWords.begin(), kKeptWords.end(), word) == kKeptWords.end();
}

} // namespace

namespace setting_keys {
std::string Label(const ManifestSetting &s) { return s.id; }
std::string Help(const ManifestSetting &s) { return s.id + ".help"; }
std::string Choice(const ManifestSetting &s, std::size_t index) { return s.id + ".choice." + std::to_string(index); }
std::string Group(std::string_view group_id) { return "group." + std::string(group_id); }
} // namespace setting_keys

bool ChoiceNeedsWords(std::string_view label) {
    if (SwitchKey(label)) return false;
    size_t start = 0;
    for (size_t i = 0; i <= label.size(); ++i) {
        const bool in_word = i < label.size() && (IsAsciiLetter(label[i]) || static_cast<unsigned char>(label[i]) >= 0x80);
        if (in_word) continue;
        if (Says(label.substr(start, i - start))) return true;
        start = i + 1;
    }
    return false;
}

std::string ManifestText::Word(const std::string &key, const std::string &word) const {
    if (word.empty()) return word;
    if (game_)
        if (const auto text = game_->Find(key)) return std::string(*text);
    if (const auto text = launcher_.Find(word)) return std::string(*text);
    return word;
}

std::string ManifestText::Label(const ManifestSetting &s) const { return Word(setting_keys::Label(s), s.label); }

std::string ManifestText::Help(const ManifestSetting &s) const { return Word(setting_keys::Help(s), s.help); }

std::string ManifestText::Choice(const ManifestSetting &s, std::size_t index) const {
    if (index >= s.choices.size()) return {};
    const std::string &label = s.choices[index].label;
    if (const char *key = SwitchKey(label)) {
        if (game_)
            if (const auto text = game_->Find(setting_keys::Choice(s, index))) return std::string(*text);
        return std::string(launcher_.Find(key).value_or(label));
    }
    return Word(setting_keys::Choice(s, index), label);
}

std::string ManifestText::Group(const ManifestGroup &g) const {
    if (g.name.empty()) return std::string(launcher_.Get("settings.general"));
    return Word(setting_keys::Group(g.name), g.name);
}

} // namespace infinity::core::games
