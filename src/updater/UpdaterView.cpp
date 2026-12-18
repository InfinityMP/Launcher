#include "updater/UpdaterView.h"

#include <algorithm>
#include <array>

#include "ui/pages/PageText.h"

namespace infinity::updater {

using Stage = core::update::InstallProgress::Stage;
using ui::Fill;

namespace {

struct StageRow {
    Stage stage;
    const char *key;
};
constexpr std::array<StageRow, 5> kStages = {{{Stage::Waiting, "updater.stage.waiting"},
                                              {Stage::Unpacking, "updater.stage.unpacking"},
                                              {Stage::Replacing, "updater.stage.replacing"},
                                              {Stage::PostInstall, "updater.stage.post_install"},
                                              {Stage::Starting, "updater.stage.starting"}}};

int IndexOf(Stage s) {
    for (size_t i = 0; i < kStages.size(); ++i)
        if (kStages[i].stage == s) return static_cast<int>(i);
    return s == Stage::Done ? static_cast<int>(kStages.size()) : -1;
}

} // namespace

UpdaterAction UpdaterView::Frame(kit::Ui &ui, const core::update::InstallProgress &p, const std::string &from, const std::string &to) {
    const auto &pal = ui.theme.pal;
    const bool failed = p.stage == Stage::Failed;
    const int at = IndexOf(failed ? p.failed_at : p.stage);
    const float cw = std::min(ui.W() - 160.0f, 1200.0f), x0 = (ui.W() - cw) / 2, x1 = x0 + cw;
    float y = std::max(60.0f, ui.H() / 2 - 400);

    // the title: what is being updated, from which version to which
    ui.Disc(x0 + 48, y + 48, 48, failed ? pal.bad : pal.accent);
    ui.Icon(failed ? "warning" : "download", x0 + 22, y + 22, 52, pal.on_accent, 3.0f);
    ui.TextFit(kit::Weight::Bold, 46, x0 + 128, y + 4, pal.text, Fill(text_, "updater.title"), cw - 128);
    if (!to.empty())
        ui.TextFit(kit::Weight::Regular, 30, x0 + 128, y + 60, pal.text_muted,
                   from.empty() ? to : Fill(text_, "updater.versions", {{"from", from}, {"to", to}}), cw - 128);
    y += 150;

    // the stages
    for (size_t i = 0; i < kStages.size(); ++i) {
        const int n = static_cast<int>(i);
        const bool done = n < at, current = n == at, broken = failed && current;
        const float cy = y + 34;
        if (broken) {
            ui.Disc(x0 + 26, cy, 22, pal.bad);
            ui.Icon("close", x0 + 12, cy - 14, 28, pal.on_accent, 3.0f);
        } else if (done) {
            ui.Disc(x0 + 26, cy, 22, pal.good);
            ui.Icon("check", x0 + 12, cy - 14, 28, pal.on_accent, 3.0f);
        } else if (current) {
            ui.Spinner(x0 + 26, cy, 44);
        } else {
            ui.Disc(x0 + 26, cy, 20, pal.track);
            ui.Disc(x0 + 26, cy, 14, pal.background);
        }
        const uint32_t colour = current ? pal.text : done ? pal.text_muted : pal.text_faint;
        ui.TextFit(current ? kit::Weight::Bold : kit::Weight::SemiBold, 32, x0 + 76, cy - 22, colour, Fill(text_, kStages[i].key), cw - 76);
        y += 78;
        if (current && !failed) {
            if (!p.detail.empty()) ui.TextFit(kit::Weight::Regular, 24, x0 + 76, y - 22, pal.text_muted, p.detail, cw - 76), y += 22;
            if (p.progress >= 0) { // the stage's own progress
                const float bx0 = x0 + 76, bx1 = x1, by = y + 6;
                ui.RectFill(bx0, by, bx1, by + 10, pal.track, 5);
                ui.RectFill(bx0, by, bx0 + (bx1 - bx0) * static_cast<float>(std::clamp(p.progress, 0.0, 1.0)), by + 10, pal.accent, 5);
                y += 34;
            }
        }
    }

    if (p.stage == Stage::Done) {
        y += 20;
        ui.Note(Fill(text_, "updater.done", {{"version", to}}), x0, y, x1, pal.good);
        return UpdaterAction::None;
    }
    if (!failed) return UpdaterAction::None;

    // why it failed, what is in place now, and what the player can do
    y += 20;
    y += ui.Note(Fill(text_, "updater.failed"), x0, y, x1, pal.bad) + 6;
    if (p.rolled_back) y += ui.Note(Fill(text_, "updater.rolled_back"), x0, y, x1, pal.text) + 6;
    if (!p.error.empty()) y += ui.Note(p.error, x0, y, x1, pal.text_faint) + 6;
    y += 24;
    UpdaterAction action = UpdaterAction::None;
    if (p.failed_at != Stage::Waiting) { // the launcher closed: it can be started as it is now
        kit::ButtonSpec start;
        start.id = "updater.start";
        start.icon = "play";
        start.label = Fill(text_, "updater.start");
        start.kind = kit::ButtonKind::Primary;
        start.is_default = true;
        if (ui.Button(start, x0, y).activated) action = UpdaterAction::StartLauncher;
    }
    kit::ButtonSpec close;
    close.id = "updater.close";
    close.label = Fill(text_, "updater.close");
    close.is_default = p.failed_at == Stage::Waiting;
    const float cx = p.failed_at == Stage::Waiting ? x0 : x0 + 480;
    if (ui.Button(close, cx, y).activated) action = UpdaterAction::Close;
    return action;
}

} // namespace infinity::updater
