#include "ui/pages/OnlineOptionsPage.h"

#include <algorithm>
#include <charconv>
#include <cmath>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"
#include "ui/pages/SettingRows.h"

namespace infinity::ui {

namespace {

media::DeviceKind KindOf(const std::string &kind) {
    if (kind == "camera") return media::DeviceKind::Camera;
    if (kind == "speaker") return media::DeviceKind::Speaker;
    return media::DeviceKind::Microphone;
}

bool Truthy(const std::optional<std::string> &value) {
    return value && (*value == "1" || *value == "true" || *value == "on" || *value == "yes");
}

} // namespace

OnlineOptionsPage::OnlineOptionsPage(core::games::IGameService &games, GameSelection &selection, const core::i18n::ITextCatalog &text,
                                     media::IMediaDevices &devices, media::IMicrophoneTest &microphone, media::ICameraPreview &camera)
    : games_(games), selection_(selection), text_(text), devices_(devices), microphone_(microphone), camera_(camera) {}

void OnlineOptionsPage::OnEnter() {
    settings_.reset();
    error_.clear();
    slides_.clear();
    if (selection_.game_id != shown_game_) category_ = 0, shown_game_ = selection_.game_id;
    games_.Refresh();
    const core::games::LibraryGame *g = games_.Find(selection_.game_id);
    if (!g || !g->facts.game || !g->facts.game->infinity.online_options) return;
    name_ = g->facts.game->Name();
    if (!g->facts.installed) {
        error_ = Fill(text_, "settings.not_installed");
        return;
    }
    std::string error;
    settings_ = core::games::GameSettings::Load(*g->facts.game->infinity.online_options, g->facts.Places(), {}, &error);
    if (!settings_) error_ = Fill(text_, "settings.error", {{"detail", error}});
    devices_.Refresh();
}

void OnlineOptionsPage::StopTests() {
    microphone_.Stop();
    camera_.Stop();
    testing_microphone_ = hearing_ = testing_camera_ = false;
    level_ = 0;
}

void OnlineOptionsPage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    ui.PageHeader("globe", Fill(text_, "online.title", {{"game", name_}}));
    const float top = m.header, bottom = ui.H() - m.hint_bar;
    const std::vector<core::games::ManifestGroup> groups = settings_ ? settings_->Groups() : std::vector<core::games::ManifestGroup>{};
    if (groups.empty()) { // the file cannot be read, or the game is not there: what is wrong, across the page
        ui.Note(error_.empty() ? Fill(text_, "settings.none") : error_, 160, top + 30, ui.W() - 160, error_.empty() ? 0 : ui.theme.pal.warn);
        ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}});
        return;
    }

    // [categories | the chosen one's options], as the game's settings
    std::vector<kit::SidebarItem> items;
    for (const core::games::ManifestGroup &g : groups) {
        kit::SidebarItem item;
        item.key = g.name;
        item.title = g.name.empty() ? Fill(text_, "settings.general") : ManifestWord(text_, g.name);
        item.icon = g.icon.empty() ? "globe" : g.icon;
        items.push_back(std::move(item));
    }
    category_ = std::clamp(category_, 0, static_cast<int>(items.size()) - 1);
    const int picked = ui.Sidebar("online.side", items, category_, kit::Rect{m.margin, top, m.margin + m.sidebar, bottom});
    if (picked >= 0) category_ = picked;
    if (ui.Pressed(kit::Pad::LB)) category_ = (category_ + static_cast<int>(items.size()) - 1) % static_cast<int>(items.size());
    if (ui.Pressed(kit::Pad::RB)) category_ = (category_ + 1) % static_cast<int>(items.size());
    const kit::SidebarItem &shown = items[static_cast<size_t>(category_)];
    if (shown.key != shown_category_) { // the devices of a category are tested on it only
        StopTests();
        shown_category_ = shown.key;
    }

    const float x0 = m.margin + m.sidebar + 1.5f + 62, x1 = ui.W() - m.margin - 60;
    ui.BeginGroup("online.pane");
    const float off = ui.BeginScroll("online.pane." + shown.key, kit::Rect{x0 - 40, top, x1 + 40, bottom});
    float y = top - off;
    y += ui.Section(shown.title, x0, y, x1, 30) + 8;
    if (!error_.empty()) y += ui.Note(error_, x0, y + 10, x1, ui.theme.pal.warn) + 20;
    for (const core::games::SettingView &view : settings_->Views()) {
        if (view.setting->group != shown.key) continue;
        y += view.setting->device ? DeviceRow(ui, view, x0, y, x1) : SettingRow(ui, *settings_, view, text_, slides_, "online.", x0, y, x1);
    }
    if (const auto microphone = DeviceView("microphone", &shown.key)) y += MicrophoneTest(ui, *microphone, x0, y, x1);
    if (const auto camera = DeviceView("camera", &shown.key)) y += CameraTest(ui, *camera, x0, y, x1);
    std::string error;
    if (settings_->Dirty() && !settings_->Save(&error)) error_ = Fill(text_, "settings.error", {{"detail", error}});
    ui.EndScroll(y + off - top + 40);
    ui.EndGroup();
    ui.HintBar({{kit::Pad::LB, ""}, {kit::Pad::RB, Fill(text_, "settings.categories")}, {kit::Pad::Back, Fill(text_, "hint.back")}});
}

std::optional<core::games::SettingView> OnlineOptionsPage::DeviceView(const std::string &kind, const std::string *group) const {
    for (const core::games::SettingView &view : settings_->Views())
        if (view.setting->device && view.setting->device->kind == kind && (!group || view.setting->group == *group)) return view;
    return std::nullopt;
}

float OnlineOptionsPage::Gain(const std::string &volume_key) const {
    if (volume_key.empty()) return 1.0f;
    const auto text = settings_->KeyValue(volume_key);
    double v = 100;
    if (text) std::from_chars(text->data(), text->data() + text->size(), v);
    double max = 100;
    for (const core::games::SettingView &view : settings_->Views())
        if (view.setting->slider && view.setting->slider->key == volume_key) max = view.setting->slider->max;
    const double f = max > 0 ? std::clamp(v / max, 0.0, 1.0) : 1.0;
    return static_cast<float>(f * f);
}

// The setting's devices: the system's default first, then the computer's, and the saved one when it is not plugged in.
float OnlineOptionsPage::DeviceRow(kit::Ui &ui, const core::games::SettingView &view, float x0, float y, float x1) {
    const auto &s = *view.setting;
    const media::DeviceKind kind = KindOf(s.device->kind);
    const std::vector<media::MediaDevice> &list = devices_.List(kind);
    std::vector<std::string> options{Fill(text_, kind == media::DeviceKind::Camera ? "online.first_camera" : "online.default_device")};
    int index = 0;
    for (const media::MediaDevice &d : list) {
        options.push_back(d.name);
        if (d.id == view.raw) index = static_cast<int>(options.size()) - 1;
    }
    const bool missing = !view.raw.empty() && index == 0;
    if (missing) {
        options.push_back(Fill(text_, "online.saved_device"));
        index = static_cast<int>(options.size()) - 1;
    }
    kit::RowSpec row;
    row.id = "online." + s.id;
    row.label = ManifestWord(text_, s.label);
    row.enabled = view.enabled;
    row.dot = view.changed;
    if (const std::string help = ManifestWord(text_, s.help); !help.empty()) row.captions.push_back({help, 0});
    const int before = index;
    const kit::Reply r = ui.ChoiceRow(row, options, &index, x0, y, x1);
    if (r.changed && index != before && !(missing && index == static_cast<int>(options.size()) - 1))
        settings_->PickDevice(s.id, index == 0 ? std::string() : list[static_cast<size_t>(index - 1)].id);
    return r.h;
}

// Test microphone, Hear myself and the level while it runs, then Test output: what the mod's own page offers.
float OnlineOptionsPage::MicrophoneTest(kit::Ui &ui, const core::games::SettingView &microphone, float x0, float y, float x1) {
    const float y0 = y;
    const auto speaker = DeviceView("speaker", nullptr);
    const std::string output = speaker ? speaker->raw : std::string();
    const float output_gain = speaker ? Gain(speaker->setting->device->volume) : 1.0f;
    if (!microphone.enabled && testing_microphone_) testing_microphone_ = hearing_ = false;

    y += 24;
    kit::RowSpec test;
    test.id = "online.test_mic";
    test.label = Fill(text_, "online.test_mic");
    test.enabled = microphone.enabled;
    test.captions.push_back({Fill(text_, "online.test_mic.help"), 0});
    bool testing = testing_microphone_;
    const kit::Reply tr = ui.ToggleRow(test, &testing, x0, y, x1);
    if (tr.changed && test.enabled) testing_microphone_ = testing, hearing_ = false;
    y += tr.h;
    if (testing_microphone_) {
        microphone_.SetVolumes(Gain(microphone.setting->device->volume), output_gain);
        microphone_.Start(microphone.raw, output);
        kit::RowSpec hear;
        hear.id = "online.hear";
        hear.label = Fill(text_, "online.hear");
        hear.captions.push_back({Fill(text_, "online.hear.help"), 0});
        y += ui.ToggleRow(hear, &hearing_, x0, y, x1).h;
        microphone_.SetHearing(hearing_);
        y += LevelMeter(ui, x0, y, x1);
        const media::TestState state = microphone_.State();
        if (state == media::TestState::NoDevice || state == media::TestState::Failed)
            y += ui.Note(Fill(text_, "online.no_mic"), x0, y + 12, x1, ui.theme.pal.warn) + 24;
    } else if (microphone_.State() != media::TestState::Off) {
        microphone_.Stop();
        level_ = 0;
    }

    kit::RowSpec chime;
    chime.id = "online.test_output";
    chime.label = Fill(text_, "online.test_output");
    chime.kind = kit::RowKind::Value;
    chime.value = Fill(text_, "online.test_output.value");
    chime.enabled = speaker ? speaker->enabled : microphone.enabled;
    chime.captions.push_back({Fill(text_, "online.test_output.help"), 0});
    const kit::Reply cr = ui.ActionRow(chime, x0, y, x1);
    if (cr.activated && chime.enabled) microphone_.Chime(output, output_gain);
    y += cr.h;
    return y - y0;
}

// The microphone's level as the mod's page draws it: a bar where a slider's track is, green, then amber past 70 %, red
// past 90 % (too loud: it clips); it rises at once and falls slowly.
float OnlineOptionsPage::LevelMeter(kit::Ui &ui, float x0, float y, float x1) {
    const auto &p = ui.theme.pal;
    const float h0 = ui.theme.m.row, pad = ui.theme.m.row_pad, em = ui.theme.type.row, cy = y + h0 / 2;
    level_ = std::max(microphone_.TakeLevel(), level_ - ui.Dt() * 1.5f);
    const float shown = std::clamp(level_, 0.0f, 1.0f);
    const std::string value = std::to_string(static_cast<int>(std::lround(shown * 100))) + " %";
    const float track = 420, vx1 = x1 - pad, tx1 = vx1 - 110, tx0 = tx1 - track;
    ui.RectFill(x0, y + h0 - ui.theme.m.rule, x1, y + h0, p.rule);
    ui.TextFit(kit::Weight::Regular, em, x0 + pad, cy - em * kit::kLine / 2, p.text, Fill(text_, "online.level"), tx0 - 32 - x0 - pad);
    const uint32_t colour = shown > 0.9f ? p.bad : shown > 0.7f ? p.warn : p.good;
    ui.RectFill(tx0, cy - 7, tx1, cy + 7, p.track, 7);
    if (shown > 0.005f) ui.RectFill(tx0, cy - 7, tx0 + std::max(14.0f, track * shown), cy + 7, colour, 7);
    ui.TextFit(kit::Weight::Regular, em, vx1 - ui.TextWidth(kit::Weight::Regular, em, value), cy - em * kit::kLine / 2, colour, value, 110);
    return h0;
}

// Test camera, and while it runs the picture (as the mod sends it: mirrored when its mirror is on), or why there is none.
float OnlineOptionsPage::CameraTest(kit::Ui &ui, const core::games::SettingView &camera, float x0, float y, float x1) {
    const float y0 = y;
    const auto &p = ui.theme.pal;
    if (!camera.enabled && testing_camera_) testing_camera_ = false;
    y += 24;
    kit::RowSpec test;
    test.id = "online.test_camera";
    test.label = Fill(text_, "online.test_camera");
    test.enabled = camera.enabled;
    test.captions.push_back({Fill(text_, "online.test_camera.help"), 0});
    bool testing = testing_camera_;
    const kit::Reply tr = ui.ToggleRow(test, &testing, x0, y, x1);
    if (tr.changed && test.enabled) testing_camera_ = testing;
    y += tr.h;
    if (!testing_camera_) {
        if (camera_.State() != media::TestState::Off) camera_.Stop();
        return y - y0;
    }
    const std::string &mirror = camera.setting->device->mirror;
    camera_.Start(camera.raw, !mirror.empty() && Truthy(settings_->KeyValue(mirror)));
    const Picture picture = camera_.Frame();
    const float pad = ui.theme.m.row_pad, bw = std::min(x1 - x0 - 2 * pad, 800.0f), bh = bw * 9 / 16;
    const kit::Rect box{x0 + pad, y + 20, x0 + pad + bw, y + 20 + bh};
    const float r = ui.theme.m.radius_card;
    ui.RectFill(box.x0, box.y0, box.x1, box.y1, p.surface_alt, r);
    if (picture) {
        ui.Image(picture.id, picture.w, picture.h, box.x0, box.y0, box.x1, box.y1, r);
    } else {
        const media::TestState state = camera_.State();
        const char *key = state == media::TestState::Denied     ? "online.camera_denied"
                          : state == media::TestState::Failed   ? "online.camera_failed"
                          : state == media::TestState::NoDevice ? "online.no_camera"
                                                                : "online.camera_starting";
        const bool waiting = state == media::TestState::Starting || state == media::TestState::Running;
        const float cx = (box.x0 + box.x1) / 2, cy = (box.y0 + box.y1) / 2;
        if (waiting) ui.Spinner(cx, cy - 40);
        else ui.Icon("camera", cx - 30, cy - 80, 60, p.text_faint, 2.0f);
        const std::string said = Fill(text_, key);
        const float em = ui.theme.type.caption, max = bw - 80, w = ui.TextWidth(kit::Weight::Regular, em, said);
        ui.TextWrap(kit::Weight::Regular, em, w < max ? cx - w / 2 : box.x0 + 40, cy + 10, waiting ? p.text_muted : p.warn, said, max,
                    ui.theme.type.caption_line);
    }
    y = box.y1 + 20;
    return y - y0;
}

} // namespace infinity::ui
