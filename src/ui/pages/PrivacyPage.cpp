#include "ui/pages/PrivacyPage.h"

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using Phase = core::identity::ConsentSnapshot::Phase;

namespace {

// **bold**, *em*, `code` and [text](url) as their text
std::string Plain(std::string_view s) {
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const char c = s[i];
        if (c == '*' || c == '`' || (c == '_' && (i == 0 || i + 1 == s.size() || s[i - 1] == ' ' || s[i + 1] == ' '))) continue;
        if (c == '[') {
            const size_t close = s.find("](", i);
            const size_t end = close == std::string_view::npos ? close : s.find(')', close);
            if (end != std::string_view::npos) {
                out += Plain(s.substr(i + 1, close - i - 1));
                i = end;
                continue;
            }
        }
        out += c;
    }
    return out;
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

} // namespace

std::vector<PolicyBlock> PolicyBlocks(std::string_view md) {
    std::vector<PolicyBlock> blocks;
    std::string para;
    auto flush = [&] {
        if (!para.empty()) blocks.push_back({false, Plain(para)});
        para.clear();
    };
    size_t at = 0;
    while (at <= md.size()) {
        const size_t nl = md.find('\n', at);
        const std::string_view line = Trim(md.substr(at, nl == std::string_view::npos ? std::string_view::npos : nl - at));
        at = nl == std::string_view::npos ? md.size() + 1 : nl + 1;
        if (line.empty()) {
            flush();
        } else if (line.front() == '#') {
            flush();
            blocks.push_back({true, Plain(Trim(line.substr(line.find_first_not_of('#'))))});
        } else if (line.starts_with("- ") || line.starts_with("* ")) {
            flush();
            para = "\xE2\x80\xA2 " + std::string(line.substr(2)); // a bullet
        } else {
            if (!para.empty()) para += ' ';
            para += line;
        }
    }
    flush();
    return blocks;
}

void PrivacyPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    const core::identity::ConsentSnapshot c = consent_.Consent();
    ui.PageHeader("shield", Fill(text_, "privacy.title"));
    if (c.phase == Phase::NotNeeded) { // accepted (here or elsewhere): back where the player was
        navigator_.Pop();
        return;
    }
    const float x0 = 200, x1 = ui.W() - 200, top = m.header, buttons = 140, bottom = ui.H() - m.hint_bar - buttons;
    const float off = ui.BeginScroll("privacy.text", kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top + 10 - off;
    y += ui.Note(Fill(text_, "privacy.intro"), x0, y, x1) + 24;
    if (c.phase == Phase::Loading) y += ui.Note(Fill(text_, "privacy.loading"), x0, y, x1);
    for (const PolicyBlock &b : PolicyBlocks(c.policy.text)) {
        if (b.heading) y += ui.Section(b.text, x0, y, x1, 28);
        else y += ui.Note(b.text, x0, y, x1, ui.theme.pal.text) + 12;
    }
    ui.EndScroll(y + off - top + 40);

    const float by = ui.H() - m.hint_bar - buttons + 26;
    kit::ButtonSpec accept;
    accept.id = "privacy.accept";
    accept.icon = c.phase == Phase::Accepting ? "" : "check";
    accept.label = Fill(text_, c.phase == Phase::Accepting ? "privacy.accepting" : "privacy.accept");
    accept.kind = kit::ButtonKind::Primary;
    accept.enabled = c.phase == Phase::Needed || c.phase == Phase::Failed;
    accept.is_default = true;
    if (ui.Button(accept, x0, by).activated) consent_.AcceptPrivacy();
    kit::ButtonSpec later;
    later.id = "privacy.later";
    later.label = Fill(text_, "privacy.later");
    if (ui.Button(later, x0 + 480, by).activated) navigator_.Pop();
    if (c.phase == Phase::Failed)
        ui.Note(Fill(text_, "privacy.failed", {{"code", c.error}}), x0 + 900, by + 24, x1, ui.theme.pal.warn);
}

} // namespace infinity::ui
