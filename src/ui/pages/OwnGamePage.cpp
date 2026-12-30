#include "ui/pages/OwnGamePage.h"

#include <algorithm>
#include <cstdlib>
#include <format>
#include <system_error>
#include <vector>

#include "core/games/InstallInspector.h"
#include "core/platform/Paths.h"
#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace fs = std::filesystem;
using cards::Mix;
using core::games::ArtPart;
using core::games::kArtParts;

namespace {

constexpr const char *kFolder = "owngame.folder", *kProgram = "owngame.program";
constexpr uint32_t kColours[] = {0xFF8A6BFF, 0xFF4D9BFF, 0xFF2EC4B6, 0xFF4CC76A, 0xFFF2C230, 0xFFFF8A3D, 0xFFF25C5C, 0xFFF26FB5};

const char *IconOf(ArtPart part) { return part == ArtPart::Cover ? "card" : part == ArtPart::Square ? "stop" : part == ArtPart::Hero ? "monitor" : "star"; }

ArtKind KindOf(ArtPart part) {
    switch (part) {
    case ArtPart::Cover: return ArtKind::Cover;
    case ArtPart::Square: return ArtKind::Square;
    case ArtPart::Hero: return ArtKind::Hero;
    case ArtPart::Logo: break;
    }
    return ArtKind::Logo;
}

std::string Trimmed(const std::string &s) {
    const size_t a = s.find_first_not_of(' '), b = s.find_last_not_of(' ');
    return a == std::string::npos ? std::string() : s.substr(a, b - a + 1);
}

// A folder's name as a game's: "Ship_of_Harkinian" is "Ship of Harkinian".
// As long as a name typed here may be, whole letters only.
std::string Short(std::string name) {
    size_t end = std::min<size_t>(name.size(), 60);
    while (end && end < name.size() && (static_cast<unsigned char>(name[end]) & 0xC0) == 0x80) --end;
    return name.substr(0, end);
}

std::string NameOf(const fs::path &folder) {
    std::string name = core::platform::ToUtf8(folder.has_filename() ? folder.filename() : folder.parent_path().filename());
    std::replace(name.begin(), name.end(), '_', ' ');
    return Trimmed(name);
}

} // namespace

OwnGamePage::OwnGamePage(IAppControl &app, core::games::IGameService &games, IGameArt &art, core::games::SteamGridDb &source, IRemotePictures &pictures,
                         IArtDownloads &downloads, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : app_(app), games_(games), art_(art), pictures_(pictures), downloads_(downloads), selection_(selection), text_(text), picker_(source, pictures, text) {}

void OwnGamePage::OnEnter() {
    downloads_.Ask({}); // none of an earlier page's
    game_ = {};
    if (const std::string id = std::exchange(selection_.own_game, {}); !id.empty())
        if (auto kept = games_.Own(id)) game_ = std::move(*kept);
    arguments_ = core::games::JoinArguments(game_.arguments);
    LookAtFolder();
    chosen_.clear(), had_.clear(), removed_.clear();
    if (!game_.id.empty())
        for (const ArtPart part : kArtParts)
            if (art_.Get(game_.id, KindOf(part))) had_[part] = true;
    own_colour_ = !game_.accent.empty();
    saving_ = false;
    error_.clear();
    picker_.Forget();
}

void OwnGamePage::OnLeave() {
    downloads_.Ask({});
    pictures_.LetPreviewsGo();
}

bool OwnGamePage::OnBack() {
    if (!picker_.IsOpen()) return false;
    picker_.Close();
    return true;
}

void OwnGamePage::TakePicked() {
    if (const auto picked = app_.TakePicked(kFolder); picked && !picked->empty()) {
        error_.clear();
        if (app_.IsShareCopy(*picked)) { // the launcher's own copy, which goes
            error_ = "share";
            return;
        }
        const fs::path folder = core::platform::FromUtf8(*picked);
        const bool first = game_.folder.empty(), had = manifest_.has_value();
        std::error_code ec;
        const bool inside = !game_.program.empty() && fs::exists(folder / game_.program.filename(), ec); // the same recomp, moved
        game_.program = inside ? folder / game_.program.filename() : core::games::OnlyProgram(folder);
        game_.folder = folder;
        LookAtFolder();
        if (manifest_ && (first || !had)) game_.guided = true;
        if (!manifest_) game_.guided = false;
        if (game_.name.empty()) game_.name = manifest_ && !manifest_->name.empty() ? Short(manifest_->name) : NameOf(folder);
        if (game_.guided && !inside) Guide();
    }
    if (const auto picked = app_.TakePicked(kProgram); picked && !picked->empty()) {
        error_ = app_.IsShareCopy(*picked) ? "share" : "";
        if (!error_.empty()) return;
        game_.program = core::platform::FromUtf8(*picked);
        if (game_.folder.empty()) {
            game_.folder = game_.program.parent_path();
            LookAtFolder();
            if (manifest_) game_.guided = true, arguments_ = core::games::JoinArguments(manifest_->start.args);
            if (manifest_ && game_.name.empty()) game_.name = Short(manifest_->name);
        }
        if (game_.name.empty()) game_.name = NameOf(game_.folder);
    }
}

void OwnGamePage::LookAtFolder() {
    manifest_.reset(), infinity_.clear();
    if (game_.folder.empty()) return;
    manifest_ = core::games::FolderManifest(game_.folder);
    if (!game_.id.empty()) return;
    if (const auto facts = core::games::InspectInstall(games_.Catalog(), game_.folder); facts.game && !facts.game->infinity.own && !games_.Find(facts.game->Id()))
        infinity_ = facts.game->Id();
}

void OwnGamePage::Guide() {
    if (const fs::path program = core::games::GuidedProgram(*manifest_, game_.folder); !program.empty()) game_.program = program;
    arguments_ = core::games::JoinArguments(manifest_->start.args);
}

void OwnGamePage::Choose(const ArtPicker::Choice &choice) {
    if (!choice.picture) {
        chosen_.erase(choice.part);
        if (had_.contains(choice.part)) removed_[choice.part] = true;
        return;
    }
    chosen_[choice.part] = *choice.picture;
    // on to the next kind that has none; back to the form when they all have one
    const size_t at = static_cast<size_t>(std::find(std::begin(kArtParts), std::end(kArtParts), choice.part) - std::begin(kArtParts)), n = std::size(kArtParts);
    for (size_t i = 1; i < n; ++i)
        if (const ArtPart next = kArtParts[(at + i) % n]; !Has(next)) return picker_.Show(next);
    picker_.Close();
    focus_ = std::string("owngame.part.") + core::games::ArtPartName(choice.part);
}

uint32_t OwnGamePage::Accent() const {
    return game_.accent.empty() ? 0 : 0xFF000000u | static_cast<uint32_t>(std::strtoul(game_.accent.c_str() + 1, nullptr, 16));
}

std::string OwnGamePage::WhyNot() const {
    using Setup = core::games::SetupSnapshot::Phase;
    if (app_.CanReload()) return {};
    return Fill(text_, games_.Setup().phase == Setup::Running ? "setup.error.busy" : "launcher.settings.library.why.playing");
}

std::string OwnGamePage::ErrorText(const std::string &error) const {
    if (error == "not-a-file" || error == "not-a-folder") return Fill(text_, "game.folders.error." + error);
    if (error == "disk") return Fill(text_, "setup.error.disk");
    return Fill(text_, "own.error." + error);
}

void OwnGamePage::Save() {
    error_.clear();
    std::map<std::string, std::string> urls;
    for (const auto &[part, picture] : chosen_) urls.emplace(core::games::ArtPartName(part), picture.url);
    if (urls.empty()) return Keep({});
    downloads_.Ask(std::move(urls));
    saving_ = true;
}

void OwnGamePage::Keep(core::games::OwnArt art) {
    for (const auto &[part, gone] : removed_)
        if (gone) art.try_emplace(core::games::ArtPartName(part), ""); // unless another took its place
    game_.arguments = core::games::SplitArguments(arguments_);
    std::string error;
    if (!games_.KeepOwn(game_, art, &error)) {
        error_ = error;
        return;
    }
    selection_.game_id = game_.id;
    app_.RequestReload("game"); // on Home from now on, and its page opens
}

void OwnGamePage::Frame(kit::Ui &ui) {
    const auto &m = ui.theme.m;
    TakePicked();
    if (saving_)
        if (auto lot = downloads_.Take()) {
            saving_ = false;
            if (lot->whole) Keep({lot->bytes.begin(), lot->bytes.end()});
            else error_ = "pictures";
        }
    // the cover's colour, until the player chooses one
    const auto cover = chosen_.find(ArtPart::Cover), colourful = cover != chosen_.end() ? cover : chosen_.find(ArtPart::Square);
    if (!own_colour_ && colourful != chosen_.end())
        if (const uint32_t accent = downloads_.Accent(colourful->second.thumb)) game_.accent = std::format("#{:06X}", accent & 0xFFFFFFu);

    std::vector<kit::Hint> hints;
    if (picker_.IsOpen()) {
        std::map<ArtPart, bool> has;
        std::map<ArtPart, int> ids;
        for (const ArtPart part : kArtParts) has[part] = Has(part);
        for (const auto &[part, picture] : chosen_) ids[part] = picture.id;
        const auto choice = picker_.Frame(ui, has, ids, hints);
        ui.HintBar(hints);
        if (choice) Choose(*choice);
        return;
    }
    if (!focus_.empty()) ui.SetFocus(std::exchange(focus_, {}));
    ui.PageHeader(game_.id.empty() ? "plus" : "settings", game_.id.empty() ? Fill(text_, "add.own") : Fill(text_, "own.title.edit", {{"game", game_.name}}));
    const float x0 = 160, x1 = ui.W() - 160, top = m.header, bottom = ui.H() - m.hint_bar;
    const float side = std::min(600.0f, ui.W() * 0.32f), left = x1 - side - 70;
    const bool beside = left - x0 > 700; // room for how it will look
    const float off = ui.BeginScroll("owngame.form", kit::Rect{x0 - 40, top, (beside ? left : x1) + 40, bottom});
    const float h = Form(ui, x0, top + 10 - off, beside ? left : x1);
    ui.EndScroll(h + 60);
    if (beside) Preview(ui, x1 - side, top + 30, x1);
    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}});
}

float OwnGamePage::Form(kit::Ui &ui, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float begin = y;
    y += ui.Note(Fill(text_, "own.caption"), x0, y + 16, x1) + 34;

    const auto pick = [&](const char *id, const char *icon, const std::string &label, const fs::path &path, const char *none) {
        kit::RowSpec row;
        row.id = id, row.icon = icon, row.label = label;
        row.kind = kit::RowKind::Chevron;
        row.enabled = !saving_;
        std::error_code ec;
        row.subtitle = path.empty() ? Fill(text_, none) : core::platform::ToUtf8(path);
        if (id == std::string_view(kProgram) && game_.guided && manifest_ && manifest_->prepare && !path.empty() && !fs::exists(path, ec))
            row.captions.push_back({Fill(text_, "own.program.setup"), pal.text_muted});
        row.is_default = id == std::string_view(kFolder);
        const kit::Reply r = ui.ActionRow(row, x0 - 20, y, x1 + 20);
        y += r.h + 8;
        return r.activated && row.enabled;
    };
    if (pick(kFolder, "folder", Fill(text_, "own.folder"), game_.folder, "own.folder.none")) app_.PickFolder(kFolder, Fill(text_, "own.folder.pick"));
    if (const core::games::GameDescriptor *known = infinity_.empty() ? nullptr : games_.Catalog().Find(infinity_)) { // better there: online, and updated
        y += ui.Note(Fill(text_, "own.infinity", {{"game", known->Name()}}), x0, y + 6, x1, pal.warn) + 20;
        kit::ButtonSpec there;
        there.id = "owngame.infinity";
        there.icon = "plus";
        there.label = Fill(text_, "own.infinity.add", {{"game", known->Name()}});
        there.enabled = !saving_ && WhyNot().empty();
        if (ui.Button(there, x0, y).activated && there.enabled) {
            std::string id, error;
            if (games_.AddFolder(game_.folder, &id, &error)) selection_.game_id = id, app_.RequestReload("game");
            else error_ = "disk";
        }
        y += there.height + 24;
    }
    if (manifest_) {
        kit::RowSpec guided;
        guided.id = "owngame.guided";
        guided.icon = "link";
        guided.label = Fill(text_, "own.guided");
        guided.captions.push_back({Fill(text_, "own.guided.caption"), pal.text_muted});
        guided.enabled = !saving_;
        bool on = game_.guided;
        if (const kit::Reply r = ui.ToggleRow(guided, &on, x0 - 20, y, x1 + 20); y += r.h + 8, r.changed) game_.guided = on;
    }
    if (pick(kProgram, "program", Fill(text_, "game.folders.program"), game_.program, "own.program.none")) {
#if defined(_WIN32)
        const char *kinds = "exe";
#else
        const char *kinds = ""; // an AppImage, a binary: no extension says which
#endif
        app_.PickFile(kProgram, Fill(text_, "own.program.pick"), kinds, core::platform::ToUtf8(game_.program.empty() ? game_.folder : game_.program));
    }
    const float field = std::min(560.0f, (x1 - x0) * 0.5f);
    kit::TextSpec arguments;
    arguments.id = "owngame.arguments";
    arguments.label = Fill(text_, "own.arguments");
    arguments.placeholder = Fill(text_, "own.arguments.none");
    arguments.max_length = 400;
    arguments.field_width = field;
    arguments.enabled = !saving_;
    y += ui.TextRow(arguments, &arguments_, x0 - 20, y, x1 + 20).h + 8;
    kit::TextSpec name;
    name.id = "owngame.name";
    name.label = Fill(text_, "own.name");
    name.placeholder = Fill(text_, "add.search.placeholder");
    name.max_length = 60;
    name.field_width = field;
    name.enabled = !saving_;
    if (const kit::Reply r = ui.TextRow(name, &game_.name, x0 - 20, y, x1 + 20); y += r.h, r.changed) game_.name = Trimmed(game_.name);

    y += ui.Section(Fill(text_, "own.look"), x0, y, x1, 30) + 6;
    for (const ArtPart part : kArtParts) {
        const std::string kind = core::games::ArtPartName(part);
        kit::RowSpec row;
        row.id = "owngame.part." + kind;
        row.icon = IconOf(part);
        row.label = Fill(text_, "own.part." + kind);
        row.kind = kit::RowKind::Chevron;
        row.enabled = !saving_;
        const auto picked = chosen_.find(part);
        row.subtitle = !Has(part) ? Fill(text_, "own.part.none")
                       : picked != chosen_.end() && !picked->second.author.empty() ? Fill(text_, "mods.by", {{"author", picked->second.author}})
                                                                                      : Fill(text_, "own.part.here");
        const kit::Reply r = ui.ActionRow(row, x0 - 20, y, x1 + 20);
        if (r.activated && row.enabled) picker_.Open(part, game_.name), focus_ = row.id; // where Back returns to
        y += r.h + 8;
    }
    y += Colours(ui, x0, y + 14, x1) + 40;

    const std::string why = WhyNot();
    if (!why.empty()) y += ui.Note(why, x0, y, x1, pal.warn) + 20;
    if (!error_.empty()) y += ui.Note(ErrorText(error_), x0, y, x1, pal.bad) + 20;
    kit::ButtonSpec save;
    save.id = "owngame.save";
    save.icon = game_.id.empty() ? "plus" : "check";
    save.label = Fill(text_, game_.id.empty() ? "own.save" : "own.save.edit");
    save.kind = kit::ButtonKind::Primary;
    save.enabled = !saving_ && why.empty() && !game_.folder.empty() && !game_.program.empty() && !game_.name.empty();
    const kit::Reply r = ui.Button(save, x0, y);
    if (saving_) {
        const float cx = x0 + ui.ButtonWidth(save) + 50, cy = y + save.height / 2;
        ui.Spinner(cx, cy, 36);
        ui.TextFit(kit::Weight::Regular, ui.theme.type.body, cx + 40, cy - ui.theme.type.body * kit::kLine / 2, pal.text_muted, Fill(text_, "own.saving"), x1 - cx - 40);
    }
    if (r.activated && save.enabled) Save();
    return y + save.height - begin;
}

// The game's colour: some to choose from, or its code.
float OwnGamePage::Colours(kit::Ui &ui, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float begin = y, d = 56, gap = 18;
    const uint32_t now = Accent();
    std::vector<uint32_t> colours(std::begin(kColours), std::end(kColours));
    if (now && std::find(colours.begin(), colours.end(), now) == colours.end()) colours.insert(colours.begin(), now); // the cover's, or a code's
    ui.Text(kit::Weight::SemiBold, ui.theme.type.row, x0, y, pal.text, Fill(text_, "own.accent"));
    y += ui.theme.type.row * kit::kLine + 16;
    ui.BeginGroup("owngame.colours");
    float x = x0;
    for (const uint32_t colour : colours) {
        const std::string code = std::format("#{:06X}", colour & 0xFFFFFFu);
        const kit::Reply r = ui.Stop("owngame.colour." + code, kit::Rect{x, y, x + d, y + d}, saving_ ? kit::kStopInert : 0u);
        if (r.focused) ui.FocusRing(x - 9, y - 9, x + d + 9, y + d + 9, d / 2 + 9, 0, ui.theme.m.ring);
        ui.Disc(x + d / 2, y + d / 2, d / 2, colour);
        if (colour == now) ui.Icon("check", x + (d - 30) / 2, y + (d - 30) / 2, 30, cards::OnColour(colour), 3.4f);
        if (r.activated && !saving_) game_.accent = code, own_colour_ = true;
        x += d + gap;
    }
    ui.EndGroup();
    y += d + 18;
    std::string code = game_.accent;
    kit::TextSpec typed;
    typed.id = "owngame.colour";
    typed.label = Fill(text_, "own.accent.code");
    typed.placeholder = "#8A6BFF";
    typed.max_length = 7;
    typed.field_width = 260;
    typed.enabled = !saving_;
    const kit::Reply r = ui.TextRow(typed, &code, x0 - 20, y, x1 + 20);
    if (r.changed)
        if (const std::string colour = core::games::ColourCode(code); !colour.empty()) game_.accent = colour, own_colour_ = true;
    return y + r.h - begin;
}

Picture OwnGamePage::Shown(Part part) {
    if (const auto it = chosen_.find(part); it != chosen_.end()) return pictures_.Preview(it->second.thumb);
    return Has(part) ? art_.Get(game_.id, KindOf(part)) : Picture();
}

// How it will look: its page's top, its cover and its tile.
void OwnGamePage::Preview(kit::Ui &ui, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const uint32_t accent = Accent() ? Accent() : pal.accent;
    const float w = x1 - x0, hero = w * 0.46f, radius = 22;
    const kit::Rect box{x0, y, x1, y + hero};
    ui.RectGradient(box.x0, box.y0, box.x1, box.y1, Mix(pal.background, accent, 0.45f), Mix(pal.background, accent, 0.1f), radius);
    if (const Picture p = Shown(ArtPart::Hero)) ui.Image(p.id, p.w, p.h, box.x0, box.y0, box.x1, box.y1, radius);
    const float in = 26, foot = box.y1 - in;
    if (const Picture p = Shown(ArtPart::Logo)) {
        const float k = std::min(w * 0.55f / p.w, hero * 0.5f / p.h);
        ui.Image(p.id, p.w, p.h, x0 + in, foot - p.h * k, x0 + in + p.w * k, foot);
    } else {
        ui.TextFit(kit::Weight::ExtraBold, 40, x0 + in, foot - 40 * kit::kLine, Has(ArtPart::Hero) ? 0xFFFFFFFF : pal.text, game_.name, w - 2 * in);
    }
    y = box.y1 + 24;
    const float cover = w * 0.46f, tile = w - cover - 24;
    const auto place = [&](Part part, const kit::Rect &r) {
        ui.RectFill(r.x0, r.y0, r.x1, r.y1, Mix(pal.surface_alt, pal.text, 0.05f), radius);
        if (const Picture p = Shown(part)) ui.Image(p.id, p.w, p.h, r.x0, r.y0, r.x1, r.y1, radius);
        else ui.Icon(IconOf(part), (r.x0 + r.x1) / 2 - 28, (r.y0 + r.y1) / 2 - 28, 56, pal.text_faint, 2);
    };
    place(ArtPart::Cover, kit::Rect{x0, y, x0 + cover, y + cover * 1.5f});
    place(ArtPart::Square, kit::Rect{x0 + cover + 24, y, x1, y + tile});
    // its Play button, in its colour
    const float by = y + tile + 24, bh = std::min(76.0f, y + cover * 1.5f - by), em = 28;
    if (bh < 50) return;
    const kit::Rect b{x0 + cover + 24, by, x1, by + bh};
    ui.RectGradient(b.x0, b.y0, b.x1, b.y1, Mix(accent, 0xFFFFFFFF, 0.12f), accent, 16);
    const std::string play = Fill(text_, "game.play");
    const float tw = ui.TextWidth(kit::Weight::ExtraBold, em, play) + 46, tx = (b.x0 + b.x1 - tw) / 2;
    ui.IconFill("fill.play", tx, by + (bh - 34) / 2, 34, cards::OnColour(accent), accent);
    ui.Text(kit::Weight::ExtraBold, em, tx + 46, by + (bh - em * kit::kLine) / 2, cards::OnColour(accent), play);
}

} // namespace infinity::ui
