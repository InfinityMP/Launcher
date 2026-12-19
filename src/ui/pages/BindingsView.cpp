#include "ui/pages/BindingsView.h"

#include <algorithm>
#include <cctype>
#include <utility>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

constexpr const char *kWindow = "gamesettings.bind.window";
constexpr const char *kPrefix = "gamesettings.";
constexpr uint64_t kWaitMs = 5000, kNoteMs = 6000;

kit::Glyph PadGlyph(std::string_view name) {
    using kit::Glyph;
    static constexpr std::pair<std::string_view, Glyph> kGlyphs[] = {
        {"south", Glyph::South},         {"east", Glyph::East},       {"west", Glyph::West},           {"north", Glyph::North},
        {"lstick", Glyph::L3},           {"rstick", Glyph::R3},       {"l", Glyph::L1},                {"r", Glyph::R1},
        {"start", Glyph::Start},         {"back", Glyph::Select},     {"dpad_left", Glyph::DpadLeft},  {"dpad_up", Glyph::DpadUp},
        {"dpad_right", Glyph::DpadRight}, {"dpad_down", Glyph::DpadDown}, {"zl", Glyph::L2},           {"zr", Glyph::R2}};
    for (const auto &[known, glyph] : kGlyphs)
        if (known == name) return glyph;
    return Glyph::None;
}

kit::Glyph MouseGlyph(std::string_view name) {
    if (name == "mouse_l") return kit::Glyph::MouseLeft;
    if (name == "mouse_r") return kit::Glyph::MouseRight;
    if (name == "mouse_m") return kit::Glyph::MouseMiddle;
    return kit::Glyph::None;
}

const core::games::ManifestSetting *FindAction(const std::vector<core::games::SettingView> &views, const std::string &id) {
    for (const core::games::SettingView &v : views)
        if (v.setting->id == id) return v.setting;
    return nullptr;
}

} // namespace

// A key as the player sees it: its name in their language, the character it types, else its name in capitals (F2).
std::string BindingsView::KeyText(const std::string &name) const {
    if (const auto named = text_.Find("key." + name)) return std::string(*named);
    if (name.starts_with("num") && name.size() > 3) {
        static constexpr std::pair<std::string_view, const char *> kSigns[] = {
            {"num_add", "+"}, {"num_sub", "-"}, {"num_mul", "*"}, {"num_div", "/"}, {"num_decimal", "."}};
        std::string sign = name.substr(3);
        for (const auto &[known, text] : kSigns)
            if (known == name) sign = text;
        return Fill(text_, "key.num", {{"key", sign}});
    }
    if (std::string typed = input_.KeyCharacter(name); !typed.empty()) return typed;
    std::string out = name;
    std::transform(out.begin(), out.end(), out.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
    return out;
}

void BindingsView::Cancel() {
    if (!waiting_.empty()) input_.StopCapture();
    waiting_.clear();
    note_ = {};
}

float BindingsView::Row(kit::Ui &ui, core::games::GameSettings &settings, const core::games::SettingView &view,
                        const core::games::ISettingText &words, float x0, float y, float x1) {
    const core::games::ManifestSetting &s = *view.setting;
    const auto layout = settings.LayoutInUse(input_.ControllerLayout());
    const auto &keys = settings.Bindings().Keys(s.id);
    const auto &pads = settings.Bindings().Pads(s.id, layout);
    kit::BindSpec row;
    row.id = kPrefix + s.id;
    row.label = words.Label(s);
    for (size_t i = 0; i < 2 && i < keys.size(); ++i) {
        row.cells[i] = KeyText(keys[i]);
        row.glyphs[i] = MouseGlyph(keys[i]);
    }
    if (!pads.empty()) row.glyphs[kPadCell] = PadGlyph(pads.front());
    if (!s.bind->stick.empty()) row.glyphs[kPadCell] = s.bind->stick == "left" ? kit::Glyph::LStick : kit::Glyph::RStick;
    row.cell_enabled[kPadCell] = s.bind->pad; // a stick stays a stick
    if (waiting_ == s.id) row.capturing = cell_;
    if (const std::string help = words.Help(s); !help.empty()) row.captions.push_back({help, 0});
    if (note_.id == s.id && ui.Now() < note_.until) {
        const core::games::ManifestSetting *other = nullptr;
        for (const core::games::SettingView &v : settings.Views())
            if (v.setting->id == note_.other) other = v.setting;
        if (other)
            row.captions.push_back({note_.key.empty() ? Fill(text_, "bind.swapped", {{"action", row.label}, {"other", words.Label(*other)}})
                                                      : Fill(text_, "bind.taken", {{"key", KeyText(note_.key)}, {"action", words.Label(*other)}}),
                                    ui.theme.pal.accent});
    }
    const kit::Reply r = ui.BindRow(row, x0, y, x1);
    if (r.cell >= 0 && waiting_.empty()) {
        if (r.cleared) {
            Change(ui, settings, s.id, r.cell, "");
        } else if (r.activated) {
            waiting_ = s.id, cell_ = r.cell, since_ = ui.Now();
            input_.StartCapture(cell_ == kPadCell ? CaptureKind::Pad : CaptureKind::Key);
        }
    }
    return r.h;
}

void BindingsView::Change(kit::Ui &ui, core::games::GameSettings &settings, const std::string &id, int cell, const std::string &name) {
    note_ = {};
    const bool pad = cell == kPadCell;
    const std::string other = pad ? settings.BindPad(id, settings.LayoutInUse(input_.ControllerLayout()), name)
                                  : settings.BindKey(id, static_cast<size_t>(cell), name);
    if (!other.empty()) note_ = {id, other, pad ? "" : name, ui.Now() + kNoteMs};
}

// The window over the page while a cell waits, the press, and its end: the press, Esc, or the time.
void BindingsView::Wait(kit::Ui &ui, core::games::GameSettings &settings, const std::vector<core::games::SettingView> &views,
                        const core::games::ISettingText &words) {
    if (waiting_.empty()) return;
    const core::games::ManifestSetting *action = FindAction(views, waiting_);
    const uint64_t waited = ui.Now() - since_;
    bool done = !action || waited >= kWaitMs;
    if (const auto press = input_.TakePress(); press && action && !done) {
        const auto &refuses = action->bind->refuses;
        if (press->cancelled) {
            done = true;
        } else if (std::find(refuses.begin(), refuses.end(), press->name) == refuses.end()) { // one it cannot have: still waiting
            Change(ui, settings, waiting_, cell_, press->name);
            done = true;
        }
    }
    if (done) {
        input_.StopCapture();
        waiting_.clear();
        ui.CloseModal(kWindow);
        return;
    }
    kit::ModalSpec window;
    window.id = kWindow;
    window.title = Fill(text_, cell_ == kPadCell ? "bind.press_pad" : "bind.press_key", {{"action", words.Label(*action)}});
    window.body = Fill(text_, "bind.cancel", {{"seconds", std::to_string((kWaitMs - waited + 999) / 1000)}});
    window.dismissable = false;
    ui.OpenModal(window);
}

float BindingsView::Rows(kit::Ui &ui, core::games::GameSettings &settings, const std::vector<core::games::SettingView> &views,
                         const core::games::ISettingText &words, float x0, float y, float x1) {
    const float top = y;
    y += 10;
    y += ui.Note(Fill(text_, "bind.help"), x0, y, x1) + 14;
    std::string section;
    bool any = false;
    for (const core::games::SettingView &view : views) {
        if (!view.setting->bind) continue;
        if (!any || view.setting->bind->section != section) {
            section = view.setting->bind->section;
            y += ui.Section(words.Group({section, "", false}), x0, y, x1, any ? 44 : 10);
            const std::string heads[3] = {Fill(text_, "bind.key1"), Fill(text_, "bind.key2"), Fill(text_, "bind.pad")};
            y += ui.BindHeader(heads, x0, y, x1);
            any = true;
        }
        y += Row(ui, settings, view, words, x0, y, x1);
    }
    y += 30;
    kit::RowSpec reset;
    reset.id = std::string(kPrefix) + "bind.reset";
    reset.label = Fill(text_, "bind.reset");
    reset.captions.push_back({Fill(text_, "bind.reset.help"), 0});
    const kit::Reply r = ui.ActionRow(reset, x0, y, x1);
    if (r.activated && waiting_.empty()) {
        settings.ResetBindings();
        note_ = {};
    }
    y += r.h;
    Wait(ui, settings, views, words);
    return y - top;
}

} // namespace infinity::ui
