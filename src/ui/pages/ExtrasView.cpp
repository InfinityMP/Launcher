#include "ui/pages/ExtrasView.h"

#include <algorithm>
#include <format>
#include <functional>
#include <utility>
#include <vector>

#include "core/online/Links.h"
#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using cards::Mix;
using cards::WithAlpha;
using core::games::AppExtras;
using core::games::AppFile;
using core::games::AppFileHere;
using core::games::AppFilesSnapshot;
using core::games::AppTool;

namespace {

constexpr const char *kSwitch = "Nintendo Switch", *kPs5 = "PlayStation 5"; // names: the same in every language

// The names the site offers, as the kit draws them.
const char *IconOf(const std::string &name) {
    static constexpr std::pair<const char *, const char *> kIcons[] = {{"phone", "phone"}, {"map", "map"},           {"chart", "chart"}, {"controller", "gamepad"},
                                                                       {"book", "book"},   {"download", "download"}, {"link", "link"}};
    for (const auto &[theirs, ours] : kIcons)
        if (name == theirs) return ours;
    return "toolbox";
}

// Beside a console's program, so that no tool's id can be taken for it.
AppFile Ps5File(const AppExtras &extras, const core::games::ListedFile &file) { return {extras.app, "ps5", file.repo, file.name, true}; }
AppFile ToolFile(const AppExtras &extras, const AppTool &tool, core::games::Platform system) {
    const core::games::ListedFile *file = FileFor(tool.files, system);
    return {extras.app, "tool-" + tool.id, file ? file->repo : "", file ? file->name : "", file && file->program};
}
std::string KeyOf(const AppFile &f) { return f.app + "/" + f.id; }

std::string ProgressText(const core::i18n::ITextCatalog &text, const AppFilesSnapshot &s) {
    if (s.phase == AppFilesSnapshot::Phase::Checking) return Fill(text, "game.update.checking");
    if (s.phase == AppFilesSnapshot::Phase::Unpacking) return Fill(text, "setup.stage.unpack");
    return s.total ? std::format("{} / {}", BytesText(s.received), BytesText(s.total)) : BytesText(s.received);
}

void ProgressLine(kit::Ui &ui, const AppFilesSnapshot &s, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const double share = s.phase == AppFilesSnapshot::Phase::Unpacking ? 1 : s.total ? static_cast<double>(s.received) / static_cast<double>(s.total) : 0;
    ui.RectFill(x0, y, x1, y + 10, Mix(pal.surface_alt, pal.text, 0.12f), 5);
    if (share > 0) ui.RectFill(x0, y, std::max(x0 + 10, x0 + (x1 - x0) * static_cast<float>(std::min(share, 1.0))), y + 10, accent, 5);
}

} // namespace

std::string CrossPlayTip(const core::i18n::ITextCatalog &text, const AppExtras *extras) {
    if (!extras || !extras->CrossPlay()) return {};
    std::string names = extras->on_switch ? kSwitch : "";
    if (!extras->on_ps5.empty()) names += (names.empty() ? "" : ", ") + std::string(kPs5);
    return Fill(text, "game.crossplay.tip", {{"platforms", names}});
}

ConsoleLook LookOf(core::online::PlaysOn on) {
    switch (on) {
    case core::online::PlaysOn::Switch: return {kSwitch, "fill.handheld"};
    case core::online::PlaysOn::Ps5: return {kPs5, "fill.gamepad"};
    default: return {};
    }
}

bool ExtrasView::Has(const AppExtras &extras, Platform p) {
    return p == Platform::Pc || (p == Platform::Switch ? extras.on_switch || extras.switch_apart : !extras.on_ps5.empty());
}

void ExtrasView::Start(const AppFile &file) {
    not_started_ = files_.Run(file) ? std::string() : KeyOf(file);
}

void ExtrasView::Get(const AppFile &file, bool start) {
    if (files_.Fetch(file)) coming_ = file, start_ = start, not_started_.clear();
}

void ExtrasView::Stop() {
    coming_ = {};
    files_.Cancel();
}

void ExtrasView::Follow() {
    if (coming_.app.empty()) return;
    const AppFilesSnapshot s = files_.Snapshot();
    if (s.Busy() && s.About(coming_)) return;
    const AppFile file = std::exchange(coming_, {});
    if (!s.About(file) || s.phase != AppFilesSnapshot::Phase::Ready) return;
    releases_.Ask(file.repo, true); // what was known may be from before the release it came from
    if (start_) Start(file);
}

std::optional<ExtrasView::Ps5Program> ExtrasView::Ps5(const AppExtras &extras, core::games::Platform system) {
    const core::games::ListedFile *listed = FileFor(extras.on_ps5, system);
    if (!listed) return std::nullopt;
    Ps5Program out;
    out.file = Ps5File(extras, *listed);
    const AppFileHere here = files_.Here(out.file);
    if (!here.here) return std::nullopt;
    releases_.Ask(out.file.repo);
    const core::update::LatestSnapshot latest = releases_.Snapshot(out.file.repo);
    const AppFilesSnapshot s = files_.Snapshot();
    out.name = here.program.empty() ? listed->name : core::platform::ToUtf8(here.program.filename());
    out.version = core::update::TagVersion(here.tag);
    out.asked = latest.phase;
    out.coming = s.Busy() && s.About(out.file), out.able = !s.Busy();
    if (out.coming) out.progress = ProgressText(text_, s);
    else out.problem = Problem(out.file, out.name);
    if (latest.phase != core::update::AskPhase::Known || !latest.release) return out;
    const core::games::AppFileUpdate update = CompareWith(*latest.release, out.file, here, system);
    out.version = update.version;
    if (update.other) out.newer = latest.release->version;
    return out;
}

std::string ExtrasView::UpdateText() const { return Fill(text_, "game.ps5.update", {{"tab", Fill(text_, "game.tab.install")}}); }

std::string ExtrasView::Problem(const AppFile &file, const std::string &name) const {
    if (const AppFilesSnapshot s = files_.Snapshot(); s.About(file) && s.phase == AppFilesSnapshot::Phase::Failed && !s.error.empty())
        return Fill(text_, "tools.failed", {{"detail", s.error}});
    return not_started_ == KeyOf(file) ? Fill(text_, "tools.not_started", {{"name", name}}) : std::string();
}

float ExtrasView::Platforms(kit::Ui &ui, const AppExtras &extras, bool enabled, bool ps5_update, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float h = 56, em = 24, pad = 26;
    const float keep = ui.SetAlpha(ui.Alpha() * (enabled ? 1.0f : 0.45f));
    const std::string title = Fill(text_, "game.platform");
    ui.Text(kit::Weight::Bold, em, x0, y + (h - em * kit::kLine) / 2, pal.text_muted, title);
    float x = x0 + ui.TextWidth(kit::Weight::Bold, em, title) + 24;
    struct Choice {
        Platform platform;
        const char *id, *name;
    };
    for (const Choice &c : {Choice{Platform::Pc, "game.platform.pc", "PC"}, Choice{Platform::Switch, "game.platform.switch", kSwitch}, Choice{Platform::Ps5, "game.platform.ps5", kPs5}}) {
        if (!Has(extras, c.platform)) continue;
        const bool on = platform_ == c.platform || (c.platform == Platform::Pc && !Has(extras, platform_));
        const float w = ui.TextWidth(kit::Weight::Bold, em, c.name) + 2 * pad;
        const kit::Reply r = cards::Card(ui, c.id, kit::Rect{x, y, x + w, y + h}, on ? Mix(pal.surface, accent, 0.18f) : pal.surface,
                                         on ? WithAlpha(accent, 0.6f) : WithAlpha(pal.rule, 1), h / 2, enabled ? 0u : kit::kStopInert);
        ui.Text(kit::Weight::Bold, em, x + pad, y + (h - em * kit::kLine) / 2, on ? pal.text : pal.text_muted, c.name);
        if (ps5_update && c.platform == Platform::Ps5) {
            const kit::Rect pill{x, y, x + w, y + h};
            cards::NewsDot(ui, pill);
            if (!on && (r.focused || r.hovered)) ui.ShowTip(UpdateText(), pill); // once chosen, the bar says it
        }
        if (r.activated && enabled) platform_ = c.platform;
        x += w + 22; // the focus ring's room
    }
    if (extras.switch_apart) {
        const float note = ui.theme.type.caption;
        ui.TextFit(kit::Weight::Regular, note, x + 8, y + (h - note * kit::kLine) / 2, pal.text_muted, Fill(text_, "game.platform.apart", {{"platform", kSwitch}}), x1 - x - 8);
    }
    ui.SetAlpha(keep);
    return h;
}

float ExtrasView::ConsoleBar(kit::Ui &ui, const AppExtras &extras, core::games::Platform system, bool ps5_update, uint32_t accent, float x0, float y,
                             float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const bool ps5 = platform_ == Platform::Ps5;
    const core::games::ListedFile *program = ps5 ? FileFor(extras.on_ps5, system) : nullptr;
    const AppFile file = program ? Ps5File(extras, *program) : AppFile{};
    const AppFilesSnapshot s = files_.Snapshot();
    const bool coming = program && s.Busy() && s.About(file);
    const bool enabled = !ps5 || coming || (program && !s.Busy());

    std::string icon = "download", label = Fill(text_, "game.switch.download", {{"file", "Infinity.nro"}});
    std::string about = Fill(text_, "game.switch.about"), problem;
    uint32_t fill = accent;
    if (ps5) {
        icon = coming ? "close" : "fill.play", label = Fill(text_, coming ? "setup.cancel" : "game.ps5.launch");
        about = program && ps5_update ? UpdateText() : Fill(text_, program ? "game.ps5.about" : "game.ps5.none");
        if (coming) fill = Mix(pal.surface_alt, pal.text, 0.12f);
        else if (program) problem = Problem(file, program->name);
    }

    const float em = 36, bh = 100, bw = std::max(340.0f, ui.TextWidth(kit::Weight::ExtraBold, em, label) + 150);
    const float tx = x0 + 20 + bw + 56, tw = x1 - 44 - tx;
    const auto height = [&](const std::string &t) { return t.empty() ? 0.0f : static_cast<float>(ui.Lines(kit::Weight::Regular, type.caption, t, tw).size()) * type.caption_line; };
    const float text_h = coming ? 60 : height(about) + height(problem), h = std::max(140.0f, text_h + 48), cy = y + h / 2;
    ui.RectFill(x0, y, x1, y + h, WithAlpha(pal.surface_alt, 0.9f), 26);
    ui.RectLine(x0, y, x1, y + h, WithAlpha(pal.rule, 0.9f), 26, 1.5f);

    // the button in Play's place, and as Play looks
    const kit::Rect b{x0 + 20, cy - bh / 2, x0 + 20 + bw, cy + bh / 2};
    const uint32_t fg = cards::OnColour(fill);
    const kit::Reply r = ui.Stop("game.main", b, kit::kStopDefault | (enabled ? 0u : kit::kStopInert));
    if (r.focused) {
        ui.RectFill(b.x0 - 14, b.y0 - 14, b.x1 + 14, b.y1 + 14, WithAlpha(fill, 0.22f), 30);
        ui.FocusRing(b.x0 - 8, b.y0 - 8, b.x1 + 8, b.y1 + 8, 24, 0, ui.theme.m.ring);
    }
    const float keep = ui.SetAlpha(ui.Alpha() * (enabled ? 1.0f : 0.45f));
    ui.RectGradient(b.x0, b.y0, b.x1, b.y1, Mix(fill, 0xFFFFFFFF, 0.12f), fill, 18);
    ui.HoverFill("game.main", b.x0, b.y0, b.x1, b.y1, 18);
    const float ix = (b.x0 + b.x1 - (44 + 18 + ui.TextWidth(kit::Weight::ExtraBold, em, label))) / 2;
    if (icon.starts_with("fill.")) ui.IconFill(icon, ix, cy - 22, 44, fg, fill);
    else ui.Icon(icon, ix, cy - 22, 44, fg, 2.6f);
    ui.Text(kit::Weight::ExtraBold, em, ix + 44 + 18, cy - em * kit::kLine / 2, fg, label);
    ui.SetAlpha(keep);

    if (coming) {
        ui.TextFit(kit::Weight::Bold, 26, tx, cy - 46, pal.text, program->name, tw);
        ProgressLine(ui, s, accent, tx, cy - 5, x1 - 44);
        ui.TextFit(kit::Weight::Regular, 22, tx, cy + 18, pal.text_muted, ProgressText(text_, s), tw);
    } else {
        float ty = cy - text_h / 2;
        ty += ui.TextWrap(kit::Weight::Regular, type.caption, tx, ty, pal.text_muted, about, tw, type.caption_line);
        if (!problem.empty()) ui.TextWrap(kit::Weight::Regular, type.caption, tx, ty, pal.bad, problem, tw, type.caption_line);
    }

    if (!r.activated || !enabled) return h;
    if (!ps5) {
        app_.OpenUrl(std::string(core::online::kSwitchApp));
    } else if (coming) {
        Stop();
    } else { // the one here; another is only taken when the player asks for it, in the installation's tab
        if (files_.Here(file).here) Start(file);
        if (!files_.Here(file).here) Get(file, true); // never downloaded, or found gone from its folder
    }
    return h;
}

float ExtrasView::Tools(kit::Ui &ui, const AppExtras &extras, core::games::Platform system, const core::games::InstallFacts &facts, bool setting_up, uint32_t accent,
                        float x0, float y, float x1) {
    const float top = y;
    for (const AppTool &t : extras.ToolsFor(system)) {
        Inside inside;
        if (const core::games::ListedFile *file = FileFor(t.files, system); file && file->in != core::games::ListedFile::In::Release)
            inside = {true, !setting_up, InsideOf(facts, *file)};
        y += Tool(ui, ToolFile(extras, t, system), t, inside, accent, x0, y, x1) + 20;
    }
    return y - top;
}

// One of them: what it is at the left; at the right what can be done with it.
float ExtrasView::Tool(kit::Ui &ui, const AppFile &file, const AppTool &tool, const Inside &inside, uint32_t accent, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    const bool link = !tool.url.empty();
    const AppFilesSnapshot s = files_.Snapshot();
    const bool coming = !link && s.Busy() && s.About(file);
    const AppFileHere here = link || inside.is ? AppFileHere{} : files_.Here(file);

    struct Act {
        const char *icon, *label;
        bool enabled;
        std::function<void()> run;
    };
    std::vector<Act> acts; // the first is the one to do next, and keeps its id as it changes, and so the focus
    const Act open{"play", "tools.open", true, [this, file] { Start(file); }};
    const Act folder{"folder", "tools.folder", true, [this, here] { app_.OpenFolder(core::platform::ToUtf8(here.folder)); }};
    const auto fetch = [this, file] { if (files_.Fetch(file)) not_started_.clear(); };
    if (link) acts.push_back({"link", "tools.open", true, [this, url = tool.url] { app_.OpenUrl(url); }});
    else if (inside.is) {
        const bool there = !inside.program.empty();
        acts.push_back({"play", "tools.open", there && inside.enabled, [this, file, program = inside.program] { not_started_ = files_.RunAt(program) ? std::string() : KeyOf(file); }});
        if (there) acts.push_back({"folder", "tools.folder", true, [this, at = inside.program.parent_path()] { app_.OpenFolder(core::platform::ToUtf8(at)); }});
    } else if (coming) acts.push_back({"close", "setup.cancel", true, [this] { files_.Cancel(); }});
    else {
        if (!here.program.empty()) acts.push_back(open);
        if (here.here) acts.push_back(folder);
        acts.push_back({"download", "tools.download", !s.Busy(), fetch}); // once here: the latest again, for one that does not update itself
    }

    std::vector<kit::ButtonSpec> buttons;
    float bx = x1 - 32;
    for (size_t i = 0; i < acts.size(); ++i) {
        kit::ButtonSpec b;
        b.id = "tool." + tool.id + "." + std::to_string(i), b.icon = acts[i].icon, b.label = Fill(text_, acts[i].label);
        b.kind = i == 0 && !coming ? kit::ButtonKind::Primary : kit::ButtonKind::Secondary;
        b.height = 72, b.em = 25, b.pad = 26, b.min_width = 0, b.enabled = acts[i].enabled;
        bx -= ui.ButtonWidth(b) + (i ? 14 : 0);
        buttons.push_back(std::move(b));
    }

    const float in = 32, tile = 68, tx = x0 + in + tile + 24, tw = std::max(240.0f, bx - 40 - tx);
    const std::string source = link ? tool.url.substr(8, tool.url.find('/', 8) - 8) : inside.is ? file.name : file.repo + " · " + file.name;
    const bool missing = inside.is && inside.program.empty();
    const std::string problem = link ? "" : missing ? Fill(text_, "tools.inside.missing") : Problem(file, tool.name);
    const auto lines = [&](const std::string &t) { return t.empty() ? 0.0f : static_cast<float>(ui.Lines(kit::Weight::Regular, type.caption, t, tw).size()) * type.caption_line; };
    const float text_h = 42 + lines(tool.about) + 32 + lines(problem), h = std::max(132.0f, text_h + 52);
    cards::Card(ui, "", kit::Rect{x0, y, x1, y + h}, pal.surface, WithAlpha(pal.rule, 1), 24);
    ui.RectFill(x0 + in, y + 28, x0 + in + tile, y + 28 + tile, WithAlpha(accent, 0.18f), 18);
    ui.Icon(IconOf(tool.icon), x0 + in + 14, y + 42, 40, Mix(accent, pal.text, 0.25f), 2.2f);
    float ty = y + 24;
    ui.TextFit(kit::Weight::ExtraBold, 30, tx, ty, pal.text, tool.name, tw);
    ty += 42;
    if (!tool.about.empty()) ty += ui.TextWrap(kit::Weight::Regular, type.caption, tx, ty, pal.text_muted, tool.about, tw, type.caption_line);
    if (coming) {
        const std::string said = ProgressText(text_, s);
        const float sw = ui.TextWidth(kit::Weight::Regular, 20, said) + 20;
        ProgressLine(ui, s, accent, tx, ty + 12, tx + std::max(120.0f, tw - sw));
        ui.Text(kit::Weight::Regular, 20, tx + std::max(120.0f, tw - sw) + 20, ty + 4, pal.text_muted, said);
    } else {
        ui.TextFit(kit::Weight::Regular, 20, tx, ty + 4, pal.text_faint, source, tw);
    }
    ty += 32;
    if (!problem.empty()) ui.TextWrap(kit::Weight::Regular, type.caption, tx, ty, missing ? pal.text_muted : pal.bad, problem, tw, type.caption_line);

    // The whole row is the first one's stop, up to its button's end: the buttons' widths differ, and going down from the tabs would
    // skip the tools whose button is farther to the side.
    const kit::ButtonSpec &main = buttons.front();
    const float bw = ui.ButtonWidth(main), by = y + (h - main.height) / 2, by1 = by + main.height;
    const bool primary = main.kind == kit::ButtonKind::Primary;
    const kit::Reply row = ui.Stop(main.id, kit::Rect{x0, y, bx + bw, y + h}, main.enabled ? 0u : kit::kStopInert);
    if (row.focused) ui.FocusRing(x0, y, x1, y + h, 24, 0, ui.theme.m.ring);
    const float keep = ui.SetAlpha(ui.Alpha() * (main.enabled ? 1.0f : 0.4f));
    const uint32_t fill = primary ? accent : Mix(pal.surface_alt, pal.text, 0.12f), fg = cards::OnColour(fill);
    ui.RectFill(bx, by, bx + bw, by1, fill, main.radius);
    if (main.enabled) ui.HoverFill(main.id, bx, by, bx + bw, by1, main.radius);
    ui.Icon(main.icon, bx + main.pad, by + (main.height - 38) / 2, 38, fg, 2.2f);
    ui.Text(main.weight, main.em, bx + main.pad + 38 + 16, by + (main.height - main.em * kit::kLine) / 2, fg, main.label);
    ui.SetAlpha(keep);
    if (row.activated && main.enabled) acts.front().run();
    bx += bw + 14;
    for (size_t i = 1; i < buttons.size(); ++i) {
        const kit::Reply r = ui.Button(buttons[i], bx, by);
        bx += r.w + 14;
        if (r.activated) acts[i].run();
    }
    return h;
}

} // namespace infinity::ui