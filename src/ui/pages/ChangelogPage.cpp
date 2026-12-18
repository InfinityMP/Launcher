#include "ui/pages/ChangelogPage.h"

#include <algorithm>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using Phase = core::update::UpdateSnapshot::Phase;

namespace {

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) s.remove_prefix(1);
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) s.remove_suffix(1);
    return s;
}

// "0.1.1 (2026-12-18)", "0.1.1 — 2026-12-18" or "Unreleased": the version, then its date
void SplitHeading(std::string_view heading, ChangelogRelease &r) {
    heading = Trim(heading);
    if (!heading.empty() && heading.back() == ')') {
        if (const size_t open = heading.rfind('('); open != std::string_view::npos) {
            r.version = std::string(Trim(heading.substr(0, open)));
            r.date = std::string(Trim(heading.substr(open + 1, heading.size() - open - 2)));
            return;
        }
    }
    for (std::string_view dash : {" \xE2\x80\x94 ", " \xE2\x80\x93 ", " - "}) // em dash, en dash, hyphen
        if (const size_t at = heading.find(dash); at != std::string_view::npos) {
            r.version = std::string(Trim(heading.substr(0, at)));
            r.date = std::string(Trim(heading.substr(at + dash.size())));
            return;
        }
    r.version = std::string(heading);
}

constexpr float kWidth = 1300; // the text's column, as MKWMP's What's New

} // namespace

std::vector<ChangelogRelease> ParseChangelog(std::string_view md) {
    std::vector<ChangelogRelease> out;
    bool fence = false;
    size_t at = 0;
    while (at < md.size()) {
        const size_t nl = md.find('\n', at);
        const std::string_view line = md.substr(at, nl == std::string_view::npos ? std::string_view::npos : nl - at);
        at = nl == std::string_view::npos ? md.size() : nl + 1;
        if (Trim(line).starts_with("```")) fence = !fence;
        if (!fence && line.starts_with("## ")) {
            out.emplace_back();
            SplitHeading(line.substr(3), out.back());
            continue;
        }
        if (out.empty()) continue; // the title and what it says above the first version
        out.back().body += line;
        out.back().body += '\n';
    }
    for (ChangelogRelease &r : out) { // the blank lines around its text
        const size_t first = r.body.find_first_not_of(" \t\r\n");
        r.body = first == std::string::npos ? std::string() : r.body.substr(first, r.body.find_last_not_of(" \t\r\n") - first + 1);
    }
    return out;
}

ChangelogPage::ChangelogPage(core::update::IUpdates &updates, IAppControl &app, std::string_view changelog,
                             const core::i18n::ITextCatalog &text)
    : updates_(updates), app_(app), text_(text) {
    for (ChangelogRelease &r : ParseChangelog(changelog))
        if (!Trim(r.body).empty()) releases_.push_back(std::move(r)); // an empty "Unreleased" says nothing
    docs_.resize(releases_.size());
    for (size_t i = 0; i < releases_.size(); ++i) docs_[i].Set(releases_[i].body);
}

float ChangelogPage::Banner(kit::Ui &ui, float x0, float y, float x1) {
    const core::update::UpdateSnapshot u = updates_.Snapshot();
    const bool shown = u.phase == Phase::Available || u.phase == Phase::Downloading || u.phase == Phase::Ready || u.phase == Phase::Failed;
    if (!shown || (banner_closed_ && u.phase == Phase::Available)) return 0;
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const float pad = 32, icon = 48, tx = x0 + pad + icon + 28, tx1 = x1 - pad;
    std::string title, detail;
    switch (u.phase) {
    case Phase::Downloading:
        title = Fill(text_, "whatsnew.update.downloading", {{"version", u.version}});
        detail = Fill(text_, "home.update.downloading", {{"percent", std::to_string(static_cast<int>(u.progress * 100))}});
        break;
    case Phase::Ready:
        title = Fill(text_, "whatsnew.update.ready", {{"version", u.version}});
        detail = Fill(text_, "home.update.ready.tip");
        break;
    case Phase::Failed:
        title = Fill(text_, "home.update.failed");
        detail = u.error;
        break;
    default:
        title = Fill(text_, "whatsnew.update.available", {{"version", u.version}});
        detail = Fill(text_, "whatsnew.update.body", {{"current", updates_.Current()}});
        break;
    }
    // measured first: the card goes under it
    const float title_h = type.heading * kit::kLine;
    const float detail_h = static_cast<float>(ui.Lines(kit::Weight::Regular, type.caption, detail, tx1 - tx).size()) * type.caption_line;
    const bool buttons = u.phase != Phase::Downloading;
    const float bar_h = u.phase == Phase::Downloading ? 26 : 0;
    const float h = pad + title_h + 6 + detail_h + (buttons ? 24 + ui.theme.m.button_height : 0) + bar_h + pad;
    ui.RectFill(x0, y, x1, y + h, pal.accent_soft, ui.theme.m.radius_card);
    ui.Icon(u.phase == Phase::Failed ? "warning" : "download", x0 + pad, y + pad + 4, icon, u.phase == Phase::Failed ? pal.warn : pal.accent, 2.0f);
    float cy = y + pad;
    ui.Text(kit::Weight::Bold, type.heading, tx, cy, pal.text, title);
    cy += title_h + 6;
    cy += ui.TextWrap(kit::Weight::Regular, type.caption, tx, cy, pal.text_muted, detail, tx1 - tx, type.caption_line);
    if (u.phase == Phase::Downloading) {
        const float by = cy + 14;
        ui.RectFill(tx, by, tx1, by + 10, pal.track, 5);
        ui.RectFill(tx, by, tx + (tx1 - tx) * static_cast<float>(std::clamp(u.progress, 0.0, 1.0)), by + 10, pal.accent, 5);
    }
    if (buttons) {
        const float by = cy + 24;
        kit::ButtonSpec go;
        go.id = "whatsnew.update";
        go.kind = kit::ButtonKind::Primary;
        go.is_default = true;
        go.icon = u.phase == Phase::Ready ? "refresh" : "download";
        go.label = Fill(text_, u.phase == Phase::Ready ? "whatsnew.update.restart" : u.phase == Phase::Failed ? "whatsnew.update.retry" : "home.update.install");
        const kit::Reply r = ui.Button(go, tx, by);
        if (r.activated) {
            if (u.phase == Phase::Ready) app_.RequestRestart();
            else updates_.Install();
        }
        if (u.phase == Phase::Available) {
            kit::ButtonSpec later;
            later.id = "whatsnew.later";
            later.label = Fill(text_, "whatsnew.update.later");
            if (ui.Button(later, tx + ui.ButtonWidth(go) + 20, by).activated) {
                banner_closed_ = true;
                updates_.Dismiss();
            }
        }
    }
    return h;
}

float ChangelogPage::ReleaseHeader(kit::Ui &ui, const ChangelogRelease &r, float x0, float y) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const bool coming = r.version == "Unreleased";
    const std::string name = coming ? Fill(text_, "whatsnew.unreleased") : r.version;
    const float em = type.heading, line = em * kit::kLine;
    ui.Text(kit::Weight::Bold, em, x0, y, pal.text, name);
    float x = x0 + ui.TextWidth(kit::Weight::Bold, em, name) + 22;
    if (!r.date.empty()) {
        const float cap = type.caption;
        ui.Text(kit::Weight::Regular, cap, x, y + (line - cap * kit::kLine) / 2, pal.text_muted, r.date);
        x += ui.TextWidth(kit::Weight::Regular, cap, r.date) + 22;
    }
    if (!coming && core::update::CompareVersions(r.version, updates_.Current()) == 0) { // the one running
        const std::string mine = Fill(text_, "whatsnew.this_version");
        const float pem = 21, pw = ui.TextWidth(kit::Weight::Bold, pem, mine) + 32, ph = 42, py = y + (line - ph) / 2;
        ui.RectFill(x, py, x + pw, py + ph, pal.accent_soft, ph / 2);
        ui.Text(kit::Weight::Bold, pem, x + 16, py + (ph - pem * kit::kLine) / 2, pal.accent, mine);
    }
    return line + 14;
}

void ChangelogPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    const auto &pal = ui.theme.pal;
    ui.PageHeader("bell", Fill(text_, "whatsnew.title"));
    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}});
    const float width = std::min(kWidth, ui.W() - 2 * m.margin);
    const float x0 = (ui.W() - width) / 2, x1 = x0 + width, top = m.header, bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("whatsnew.text", kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top + 26 - off;
    if (const float banner = Banner(ui, x0, y, x1); banner > 0) y += banner + 40;
    if (releases_.empty()) y += ui.Note(Fill(text_, "whatsnew.empty"), x0, y, x1);
    for (size_t i = 0; i < releases_.size(); ++i) {
        y += ReleaseHeader(ui, releases_[i], x0, y);
        const float h = docs_[i].Layout(ui, width);
        docs_[i].Draw(ui, x0, y, top, bottom, pal.text, pal.text_muted);
        y += h + 40;
        if (i + 1 < releases_.size()) {
            ui.RectFill(x0, y - 20, x1, y - 20 + m.rule, pal.rule);
            y += 20;
        }
    }
    ui.EndScroll(y + off - top + 40);
}

} // namespace infinity::ui
