#include "core/settings/Ini.h"

#include <algorithm>
#include <fstream>
#include <sstream>
#include <system_error>
#include <vector>

namespace infinity::core::settings {

namespace {

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

struct Line {
    std::string text;
    std::string key;     // "" for a comment, a section or a blank line
    std::string section; // the section it is in
    bool header = false;
};

std::vector<Line> Parse(std::string_view text) {
    std::vector<Line> lines;
    std::string section;
    size_t at = 0;
    while (at < text.size()) {
        const size_t nl = text.find('\n', at);
        std::string_view raw = text.substr(at, nl == std::string_view::npos ? std::string_view::npos : nl - at);
        at = nl == std::string_view::npos ? text.size() : nl + 1;
        if (!raw.empty() && raw.back() == '\r') raw.remove_suffix(1);
        Line l;
        l.text = std::string(raw);
        const std::string_view t = Trim(raw);
        if (t.starts_with('[') && t.ends_with(']')) {
            section = std::string(Trim(t.substr(1, t.size() - 2)));
            l.header = true;
        } else if (!t.empty() && t.front() != '#' && t.front() != ';') {
            if (const size_t eq = t.find('='); eq != std::string_view::npos) l.key = std::string(Trim(t.substr(0, eq)));
        }
        l.section = section;
        lines.push_back(std::move(l));
    }
    return lines;
}

} // namespace

std::optional<std::string> IniValue(std::string_view text, std::string_view key) {
    for (const Line &l : Parse(text))
        if (l.key == key) return std::string(Trim(std::string_view(l.text).substr(l.text.find('=') + 1)));
    return std::nullopt;
}

std::string EditIni(std::string_view text, const std::vector<IniChange> &changes) {
    std::vector<Line> lines = Parse(text);
    for (const IniChange &c : changes) {
        auto found = std::find_if(lines.begin(), lines.end(), [&](const Line &l) { return l.key == c.key; });
        if (found != lines.end()) {
            if (c.only_if_absent) continue;
            if (c.value.empty()) {
                lines.erase(found);
                continue;
            }
            found->text = c.key + "=" + c.value;
            // the same key again further down would win in some readers: only one kept
            lines.erase(std::remove_if(std::next(found), lines.end(), [&](const Line &l) { return l.key == c.key; }), lines.end());
            continue;
        }
        if (c.value.empty()) continue;
        Line add;
        add.text = c.key + "=" + c.value;
        add.key = c.key;
        add.section = c.section;
        // after the last line of its section (a new section at the end)
        auto last = lines.end();
        for (auto it = lines.begin(); it != lines.end(); ++it)
            if (it->section == c.section && (!it->text.empty() || it->header)) last = std::next(it);
        if (last == lines.end() && !c.section.empty() &&
            std::none_of(lines.begin(), lines.end(), [&](const Line &l) { return l.header && l.section == c.section; })) {
            if (!lines.empty() && !lines.back().text.empty()) lines.push_back({});
            Line header;
            header.text = "[" + c.section + "]";
            header.section = c.section;
            header.header = true;
            lines.push_back(header);
            lines.push_back(add);
        } else if (last == lines.end() && c.section.empty()) {
            // the top: before the first section
            auto first = std::find_if(lines.begin(), lines.end(), [](const Line &l) { return l.header; });
            lines.insert(first, add);
        } else {
            lines.insert(last, add);
        }
    }
    std::string out;
    for (const Line &l : lines) out += l.text + "\n";
    return out;
}

bool EditIniFile(const std::filesystem::path &file, const std::vector<IniChange> &changes) {
    std::string text;
    std::error_code ec;
    if (std::filesystem::exists(file, ec)) {
        std::ifstream in(file, std::ios::binary);
        if (!in) return false;
        std::ostringstream s;
        s << in.rdbuf();
        text = s.str();
    }
    const std::string edited = EditIni(text, changes);
    if (edited == text || (text.empty() && edited.empty())) return true;
    std::filesystem::create_directories(file.parent_path(), ec);
    const std::filesystem::path temp = file.string() + ".infinity-new";
    {
        std::ofstream out(temp, std::ios::binary | std::ios::trunc);
        if (!out) return false;
        out << edited;
        if (!out.flush()) return false;
    }
    std::filesystem::rename(temp, file, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        return false;
    }
    return true;
}

} // namespace infinity::core::settings
