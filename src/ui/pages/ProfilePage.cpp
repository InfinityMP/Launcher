#include "ui/pages/ProfilePage.h"

#include <algorithm>
#include <cctype>
#include <iterator>
#include <vector>

#include "ui/kit/widgets/kit.h"
#include "ui/pages/Cards.h"
#include "ui/pages/PageText.h"

namespace infinity::ui {

using cards::Mix;
using cards::WithAlpha;
using core::identity::FriendEntry;
using core::identity::FriendsSnapshot;
using core::online::Profile;
using core::online::ProfileFriend;
using core::online::ProfileSnapshot;
using core::online::ReportReason;

namespace {

constexpr uint64_t kRefreshMs = 60000; // what they play changes: asked again every minute while open
// the backdrop's two colours (the avatar's ring and its glow), and Steam's blue of a player online
constexpr uint32_t kCyan = 0xFF2BD9FF, kMagenta = 0xFFF048FF, kOnline = 0xFF57CBDE;
constexpr float kAvatar = 216, kRing = 9;      // the avatar across, its ring
constexpr float kFade = 120;                   // the band's bottom, fading into the page
constexpr float kTileH = 124, kTileGap = 14;   // a count's glass tile
constexpr float kButtonH = 72, kButtonGap = 14;
constexpr float kFriendRow = 84, kFriendStep = 90;
constexpr float kStackBelowPx = 1400;          // a window narrower than this (in pixels) stacks the two columns
constexpr const char *kRemoveModal = "profile.remove.modal";
constexpr const char *kReportModal = "profile.report.modal";

// The reasons a report offers, in its modal's order, and their words.
struct Reason {
    ReportReason reason;
    const char *key;
};
constexpr Reason kReasons[] = {{ReportReason::Cheating, "profile.report.cheating"},
                               {ReportReason::OffensiveName, "profile.report.name"},
                               {ReportReason::Harassment, "profile.report.harassment"},
                               {ReportReason::Other, "profile.report.other"}};

bool SameName(const std::string &a, const std::string &b) {
    return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                      [](char x, char y) { return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y)); });
}

bool Lists(const std::vector<FriendEntry> &list, const std::string &name) {
    return std::any_of(list.begin(), list.end(), [&](const FriendEntry &f) { return SameName(f.name, name); });
}

// What is drawn while it lives takes another palette (the band's dark one), the page's given back after.
class PaletteScope {
  public:
    PaletteScope(kit::Ui &ui, const kit::Palette &pal) : ui_(ui), kept_(ui.theme.pal) { ui_.theme.pal = pal; }
    ~PaletteScope() { ui_.theme.pal = kept_; }
    PaletteScope(const PaletteScope &) = delete;
    PaletteScope &operator=(const PaletteScope &) = delete;

  private:
    kit::Ui &ui_;
    kit::Palette kept_;
};

} // namespace

ProfilePage::ProfilePage(INavigator &navigator, core::online::IPlayerProfiles &profiles, core::online::IPlayerReports &reports,
                         core::identity::IFriends &friends, core::identity::ISignIn &signin, core::games::IGameService &games, IGameArt &art,
                         IBrandArt &brand, IRemotePictures &pictures, GameSelection &selection, const core::i18n::ITextCatalog &text)
    : navigator_(navigator), profiles_(profiles), reports_(reports), friends_(friends), signin_(signin), games_(games), art_(art), brand_(brand),
      pictures_(pictures), selection_(selection), text_(text), games_view_(navigator, games, art, selection, text), account_(signin, text),
      name_(selection.player) {
    selection_.player.clear();
}

void ProfilePage::Open(const std::string &player) {
    selection_.player = player;
    navigator_.Push(kId);
}

const kit::Palette &ProfilePage::Dark(const kit::Ui &ui) {
    if (!dark_ || dark_contrast_ != ui.theme.contrast) {
        dark_ = kit::Theme(kit::Scheme::Dark, ui.theme.contrast).pal;
        dark_contrast_ = ui.theme.contrast;
    }
    return *dark_;
}

void ProfilePage::Frame(kit::Ui &ui) {
    // signed out from the account's modal here: the welcome page, as Home goes
    if (account_opened_ && signin_.Snapshot().phase == core::identity::SignInSnapshot::Phase::SignedOut) {
        navigator_.Reset("signin");
        return;
    }
    Outcomes(ui);
    if (refreshed_at_ == 0) refreshed_at_ = ui.Now();
    if (ui.Pressed(kit::Pad::Y) || ui.Now() - refreshed_at_ > kRefreshMs) {
        profiles_.Refresh(name_);
        refreshed_at_ = ui.Now();
    }
    const ProfileSnapshot s = profiles_.Snapshot(name_);
    if (!s.profile) {
        Problem(ui, s);
        ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Y, Fill(text_, "profile.refresh")}});
        return;
    }
    const Profile &p = *s.profile;

    // one page that scrolls: the band, then the games and the friends
    const auto &m = ui.theme.m;
    const float bottom = ui.H() - m.hint_bar;
    const float off = ui.BeginScroll("profile.page", kit::Rect{0, 0, ui.W(), bottom});
    const float inset = std::max(m.margin + 8, (ui.W() - 2000) / 2), x0 = inset, x1 = ui.W() - inset;
    float y = -off;
    y += Band(ui, p, y, x0, x1);
    y += Body(ui, p, x0, y + 8, x1) + 8;
    ui.EndScroll(y + off + 40);
    Modals(ui);

    ui.HintBar({{kit::Pad::Back, Fill(text_, "hint.back")}, {kit::Pad::Accept, Fill(text_, "hint.select")}, {kit::Pad::Y, Fill(text_, "profile.refresh")}});
}

// No profile to show: loading, or why not, in the middle of the page.
void ProfilePage::Problem(kit::Ui &ui, const ProfileSnapshot &s) {
    using P = ProfileSnapshot::Problem;
    const auto &pal = ui.theme.pal;
    ui.PageHeader("user", name_.empty() ? Fill(text_, "profile.title") : name_);
    const float cx = ui.W() / 2, cy = (ui.theme.m.header + ui.H() - ui.theme.m.hint_bar) / 2, w = std::min(1000.0f, ui.W() - 2 * ui.theme.m.margin);
    if (s.loading || s.problem == P::None) {
        ui.Spinner(cx, cy - 40, 56);
        const std::string loading = Fill(text_, "profile.loading");
        ui.Text(kit::Weight::SemiBold, 28, cx - ui.TextWidth(kit::Weight::SemiBold, 28, loading) / 2, cy + 20, pal.text_muted, loading);
        return;
    }
    const char *icon = "warning", *key = "profile.error.unavailable";
    if (s.problem == P::Offline) icon = "signalOff", key = "profile.error.offline";
    if (s.problem == P::SignedOut) icon = "lock", key = "profile.error.signed_out";
    if (s.problem == P::NotFound) icon = "user", key = "profile.error.not_found";
    ui.Icon(icon, cx - 36, cy - 110, 72, pal.text_muted, 2.4f);
    const std::string why = Fill(text_, key, {{"name", name_}});
    const auto lines = ui.Lines(kit::Weight::SemiBold, 30, why, w);
    float y = cy - 10;
    for (const std::string &line : lines) {
        ui.Text(kit::Weight::SemiBold, 30, cx - ui.TextWidth(kit::Weight::SemiBold, 30, line) / 2, y, pal.text, line);
        y += 42;
    }
}

// The band across the page: Infinity's backdrop, darker at the name's side and at the window's top, fading into the
// page at its bottom. What is on it takes the dark palette in either theme: the avatar at the left, the gamertag and
// what they do beside it, the counts and the actions at the right, all above the fade.
float ProfilePage::Band(kit::Ui &ui, const Profile &p, float top, float x0, float x1) {
    const uint32_t page = ui.theme.pal.background;
    const kit::Palette &dark = Dark(ui);
    const uint32_t night = dark.background;
    const float h = std::clamp(ui.H() * 0.43f, 420.0f, 520.0f), bottom = top + h;
    ui.RectFill(0, top, ui.W(), bottom, night);
    if (const ui::Picture back = brand_.Backdrop()) ui.Image(back.id, back.w, back.h, 0, top, ui.W(), bottom);
    else ui.RectSweep(0, top, ui.W(), bottom, Mix(night, kCyan, 0.2f), Mix(night, kMagenta, 0.2f));
    ui.RectSweep(0, top, ui.W() * 0.62f, bottom, WithAlpha(night, 0.78f), WithAlpha(night, 0));
    ui.RectFade(0, top, ui.W(), top + 110, WithAlpha(night, 0.6f), WithAlpha(night, 0));
    ui.RectFade(0, bottom - kFade, ui.W(), bottom + 1, WithAlpha(page, 0), page);

    const PaletteScope scope(ui, dark);
    const float cy = top + (h - kFade) / 2 + 6;
    const float right = Side(ui, p, cy, x1);
    const float face = Avatar(ui, p, x0 + 8, cy);
    Identity(ui, p, face + 44, cy, right - 48);
    return h;
}

// The avatar in a glow and a ring of the backdrop's colours, cyan to magenta, with the dot of what they do.
float ProfilePage::Avatar(kit::Ui &ui, const Profile &p, float x0, float cy) {
    const auto &pal = ui.theme.pal;
    const float r = kAvatar / 2, outer = r + kRing, cx = x0 + outer;
    for (int i = 3; i >= 1; --i) ui.Disc(cx, cy, outer + 8.0f * static_cast<float>(i), WithAlpha(Mix(kCyan, kMagenta, 0.5f), 0.07f));
    ui.RectGradient(cx - outer, cy - outer, cx + outer, cy + outer, kCyan, kMagenta, outer);
    ui.Disc(cx, cy, r + 3, pal.background);
    kit::Art face;
    face.avatar = true;
    face.round = true;
    face.name = p.name;
    face.image = pictures_.Avatar(p.avatar).id;
    ui.DrawArt(face, cx - r, cy - r, kAvatar);
    const uint32_t state = !p.playing_title.empty() ? pal.good : p.online ? kOnline : pal.text_faint;
    const float dx = cx + r * 0.7071f, dy = cy + r * 0.7071f;
    ui.Disc(dx, dy, 25, pal.background);
    ui.Disc(dx, dy, 17, state);
    return cx + outer;
}

// The gamertag, big with a soft shadow, a chip for the player's own profile or a friend's; under it what they do now
// (the game with its picture, online, offline) and where in the game they are.
void ProfilePage::Identity(kit::Ui &ui, const Profile &p, float x0, float cy, float x1) {
    const auto &pal = ui.theme.pal;
    const float width = std::max(240.0f, x1 - x0);
    cards::Chip chip;
    chip.text = p.relation == "owner" ? Fill(text_, "game.board.me") : TieWith(p) == Tie::Friend ? Fill(text_, "profile.relation.friend") : "";
    chip.fill = WithAlpha(0xFFFFFFFF, 0.14f);
    chip.fg = 0xFFFFFFFF;
    chip.height = 38;
    chip.em = 20;
    chip.weight = kit::Weight::Bold;
    const float chip_w = chip.text.empty() ? 0 : cards::ChipWidth(ui, chip) + 20;
    const float em = 76, ny = cy - em * kit::kLine + 4, name_max = std::max(120.0f, width - chip_w);
    ui.TextFit(kit::Weight::ExtraBold, em, x0 + 1, ny + 8, 0xFF000000, p.name, name_max, 0.2f);
    ui.TextFit(kit::Weight::ExtraBold, em, x0 + 2, ny + 3, 0xFF000000, p.name, name_max, 0.45f);
    ui.TextFit(kit::Weight::ExtraBold, em, x0, ny, 0xFFFFFFFF, p.name, name_max);
    if (!chip.text.empty())
        cards::DrawChip(ui, chip, x0 + std::min(ui.TextWidth(kit::Weight::ExtraBold, em, p.name), name_max) + 20, ny + (em * kit::kLine - chip.height) / 2);

    const float sy = cy + 12, line = 32 * kit::kLine;
    if (p.playing_title.empty()) {
        ui.TextFit(kit::Weight::Bold, 32, x0, sy, p.online ? kOnline : pal.text_muted, Fill(text_, p.online ? "friends.state.online" : "friends.state.offline"),
                   width);
        return;
    }
    float sx = x0;
    const core::games::GameDescriptor *game = PortalGame(games_, p.playing_game);
    if (const ui::Picture pic = game ? art_.Get(game->Id(), ArtKind::Square) : ui::Picture()) {
        const float ic = 44;
        ui.Image(pic.id, pic.w, pic.h, sx, sy + (line - ic) / 2, sx + ic, sy + (line + ic) / 2, 10);
        sx += ic + 14;
    }
    ui.TextFit(kit::Weight::Bold, 32, sx, sy, pal.good, Fill(text_, "friends.playing", {{"game", p.playing_title}}), x0 + width - sx);
    std::string where = p.in_lobby ? p.playing_state : Fill(text_, "profile.in_menus");
    if (p.in_lobby && !p.playing_course.empty()) where += (where.empty() ? "" : " \xC2\xB7 ") + p.playing_course;
    if (!where.empty()) ui.TextFit(kit::Weight::Regular, 25, sx, sy + line + 4, pal.text_muted, where, x0 + width - sx);
}

// At the band's right: the counts in glass tiles (their games, their friends, their best leaderboard place), and under
// them the actions as the kit's buttons, both rows ending at x1.
float ProfilePage::Side(kit::Ui &ui, const Profile &p, float cy, float x1) {
    const auto &pal = ui.theme.pal;
    struct Count {
        std::string value, label;
    };
    std::vector<Count> counts = {{std::to_string(core::online::NumbersByGame(p).size()), Fill(text_, "profile.games")}};
    if (p.friends_visible) counts.push_back({std::to_string(p.friends.size()), Fill(text_, "profile.friends")});
    int best = 0;
    for (const core::online::GameStats &s : p.stats)
        if (s.rank > 0 && (best == 0 || s.rank < best)) best = s.rank;
    if (best > 0) counts.push_back({"#" + std::to_string(best), Fill(text_, "profile.best_place")});

    // the actions: on another player, the friendship's and Report; on the player's own profile, the account
    const bool own = p.relation == "owner";
    const Tie tie = own ? Tie::None : TieWith(p);
    std::vector<kit::ButtonSpec> buttons;
    auto add = [&](const char *id, const char *icon, const char *label, kit::ButtonKind kind) {
        kit::ButtonSpec b;
        b.id = id, b.icon = icon, b.label = Fill(text_, label), b.kind = kind;
        b.height = kButtonH, b.em = 26, b.pad = 30, b.min_width = 0;
        b.is_default = buttons.empty();
        buttons.push_back(std::move(b));
    };
    if (own) {
        add("profile.account", "user", "profile.action.account", kit::ButtonKind::Secondary);
    } else {
        switch (tie) {
        case Tie::None: add("profile.friend", "userPlus", "profile.action.add", kit::ButtonKind::Primary); break;
        case Tie::Wants: add("profile.friend", "check", "profile.action.accept", kit::ButtonKind::Primary); break;
        case Tie::Asked: add("profile.friend", "clock", "profile.action.cancel", kit::ButtonKind::Secondary); break;
        case Tie::Friend: add("profile.friend", "close", "profile.action.remove", kit::ButtonKind::Secondary); break;
        }
        add("profile.report", "flag", "profile.action.report", kit::ButtonKind::Secondary);
    }

    std::vector<float> tile_w;
    float tiles = 0, row = 0;
    for (const Count &c : counts) {
        const float w = std::max({150.0f, ui.TextWidth(kit::Weight::ExtraBold, 50, c.value) + 44, ui.TextWidth(kit::Weight::Bold, 19, c.label) + 32});
        tile_w.push_back(w);
        tiles += w + (tiles > 0 ? kTileGap : 0);
    }
    for (const kit::ButtonSpec &b : buttons) row += ui.ButtonWidth(b) + (row > 0 ? kButtonGap : 0);
    const float y0 = cy - (kTileH + 22 + kButtonH) / 2;

    // the tiles: dark glass, a sheen from the top left, a fine light edge
    float tx = x1 - tiles;
    for (size_t i = 0; i < counts.size(); ++i) {
        const float w = tile_w[i], tx1 = tx + w, ty1 = y0 + kTileH;
        ui.RectFill(tx, y0, tx1, ty1, WithAlpha(pal.background, 0.55f), 18);
        ui.RectGradient(tx, y0, tx1, ty1, WithAlpha(0xFFFFFFFF, 0.10f), WithAlpha(0xFFFFFFFF, 0.02f), 18);
        ui.RectLine(tx, y0, tx1, ty1, WithAlpha(0xFFFFFFFF, 0.18f), 18, 1.5f);
        const Count &c = counts[i];
        ui.Text(kit::Weight::ExtraBold, 50, tx + (w - ui.TextWidth(kit::Weight::ExtraBold, 50, c.value)) / 2, y0 + 12, 0xFFFFFFFF, c.value);
        ui.Text(kit::Weight::Bold, 19, tx + (w - ui.TextWidth(kit::Weight::Bold, 19, c.label)) / 2, y0 + 84, pal.text_muted, c.label);
        tx = tx1 + kTileGap;
    }

    // the buttons: the quiet ones on a dark plate, so the backdrop never shows through their words
    const float by = y0 + kTileH + 22;
    float bx = x1 - row;
    ui.BeginGroup("profile.actions");
    for (const kit::ButtonSpec &b : buttons) {
        const float w = ui.ButtonWidth(b);
        if (b.kind != kit::ButtonKind::Primary) ui.RectFill(bx, by, bx + w, by + kButtonH, WithAlpha(pal.background, 0.62f), b.radius);
        if (ui.Button(b, bx, by).activated) {
            if (b.id == "profile.account") {
                account_opened_ = true;
                account_.Open(ui, false);
            } else if (b.id == "profile.friend") {
                OnFriendButton(ui, p, tie);
            } else {
                modal_name_ = p.name;
                kit::ModalSpec modal;
                modal.id = kReportModal;
                modal.title = Fill(text_, "profile.report.title", {{"name", p.name}});
                modal.body = Fill(text_, "profile.report.body");
                for (const Reason &r : kReasons) modal.choices.push_back({Fill(text_, r.key), Fill(text_, std::string(r.key) + ".caption"), false});
                modal.bottom = Fill(text_, "common.cancel");
                ui.OpenModal(modal);
            }
        }
        bx += w + kButtonGap;
    }
    ui.EndGroup();
    return x1 - std::max(tiles, row);
}

// Add, accept or cancel at once; removing a friend asks first. Nothing while the last action is on its way.
void ProfilePage::OnFriendButton(kit::Ui &ui, const Profile &p, Tie tie) {
    if (act_ != FriendAct::None) return;
    switch (tie) {
    case Tie::None: Act(FriendAct::Request, p.name); break;
    case Tie::Wants: Act(FriendAct::Accept, p.name); break;
    case Tie::Asked: Act(FriendAct::Cancel, p.name); break;
    case Tie::Friend: {
        modal_name_ = p.name;
        kit::ModalSpec modal;
        modal.id = kRemoveModal;
        modal.title = Fill(text_, "profile.remove.title", {{"name", p.name}});
        modal.body = Fill(text_, "profile.remove.body", {{"name", p.name}});
        kit::ModalAction remove;
        remove.label = Fill(text_, "profile.action.remove");
        remove.kind = kit::ButtonKind::Danger;
        modal.actions = {remove};
        modal.bottom = Fill(text_, "common.cancel");
        ui.OpenModal(modal);
        break;
    }
    }
}

void ProfilePage::Act(FriendAct act, const std::string &name) {
    act_ends_at_ = friends_.Snapshot().acted + 1;
    act_ = act;
    act_on_ = name;
    switch (act) {
    case FriendAct::Request: friends_.Request(name); break;
    case FriendAct::Accept: friends_.Accept(name); break;
    case FriendAct::Cancel:
    case FriendAct::Remove: friends_.Remove(name); break;
    case FriendAct::None: break;
    }
}

ProfilePage::Tie ProfilePage::TieWith(const Profile &p) const {
    const FriendsSnapshot s = friends_.Snapshot();
    if (s.phase != FriendsSnapshot::Phase::Online) return p.relation == "friend" ? Tie::Friend : Tie::None;
    if (Lists(s.friends, p.name)) return Tie::Friend;
    if (Lists(s.incoming, p.name)) return Tie::Wants;
    if (Lists(s.outgoing, p.name)) return Tie::Asked;
    return Tie::None;
}

void ProfilePage::Modals(kit::Ui &ui) {
    if (const kit::ModalResult r = ui.PollModal(kRemoveModal); r.state == kit::ModalResult::Action && r.index == 0 && act_ == FriendAct::None)
        Act(FriendAct::Remove, modal_name_);
    if (const kit::ModalResult r = ui.PollModal(kReportModal); r.state == kit::ModalResult::Choice && r.index >= 0 &&
                                                                r.index < static_cast<int>(std::size(kReasons)) && report_ticket_ == 0) {
        report_ticket_ = reports_.File(modal_name_, kReasons[r.index].reason);
        reported_ = modal_name_;
    }
    account_.ProfileChosen(ui); // the profile is this page: only Sign out acts
}

std::string ProfilePage::FriendError(const std::string &code) const {
    const auto known = text_.Find("friends.error." + code);
    return known ? std::string(*known) : Fill(text_, "friends.error.generic");
}

// A friend action or a report that ended: a toast with how it went.
void ProfilePage::Outcomes(kit::Ui &ui) {
    if (act_ != FriendAct::None) {
        const FriendsSnapshot s = friends_.Snapshot();
        if (s.acted >= act_ends_at_) {
            kit::ToastSpec t;
            t.id = "profile.friend.toast";
            t.avatar = true;
            t.avatar_name = act_on_;
            if (s.error_code.empty()) {
                const char *key = act_ == FriendAct::Request ? "profile.toast.requested"
                                  : act_ == FriendAct::Accept ? "profile.toast.accepted"
                                  : act_ == FriendAct::Cancel ? "profile.toast.cancelled"
                                                              : "profile.toast.removed";
                t.kind = kit::ToastKind::Success;
                t.title = Fill(text_, std::string(key) + ".title");
                t.body = Fill(text_, std::string(key) + ".body", {{"name", act_on_}});
            } else {
                t.kind = kit::ToastKind::Error;
                t.title = Fill(text_, "profile.toast.failed");
                t.body = FriendError(s.error_code);
            }
            ui.Toast(t);
            act_ = FriendAct::None;
            profiles_.Refresh(name_);
        }
    }
    if (report_ticket_ == 0) return;
    const std::optional<core::online::ReportOutcome> o = reports_.Take(report_ticket_);
    if (!o) return;
    report_ticket_ = 0;
    kit::ToastSpec t;
    t.id = "profile.report.toast";
    t.icon = "flag";
    if (o->filed) {
        t.kind = kit::ToastKind::Success;
        t.title = Fill(text_, "profile.toast.reported.title");
        t.body = Fill(text_, "profile.toast.reported.body", {{"name", reported_}});
    } else {
        t.kind = kit::ToastKind::Error;
        t.title = Fill(text_, "profile.toast.failed");
        t.body = o->status == 0 ? Fill(text_, "friends.error.OFFLINE")
                 : o->status == 429 ? Fill(text_, "profile.report.error.busy")
                                    : Fill(text_, "friends.error.generic");
    }
    ui.Toast(t);
}

// Under the band: the games, and their friends at the right (under the games on a narrow window).
float ProfilePage::Body(kit::Ui &ui, const Profile &p, float x0, float y, float x1) {
    if (ui.W() * ui.Scale() < kStackBelowPx) {
        const float games = games_view_.Draw(ui, p, x0, y, x1);
        return games + 16 + Friends(ui, p, x0, y + games + 16, x1, 600);
    }
    const float side = std::round((x1 - x0) * 0.32f), gap = 40, games_x1 = x1 - side - gap;
    const float games = games_view_.Draw(ui, p, x0, y, games_x1);
    return std::max(games, Friends(ui, p, games_x1 + gap, y, x1, std::max(560.0f, games - 90)));
}

// Their friends in a square panel: a face, the gamertag and (in the player's own list) what each does, each opening
// its profile. A list taller than `most` scrolls in the panel.
float ProfilePage::Friends(kit::Ui &ui, const Profile &p, float x0, float y, float x1, float most) {
    const auto &pal = ui.theme.pal;
    const float top = y;
    const std::string title = p.friends_visible ? Fill(text_, "profile.friends.count", {{"count", std::to_string(p.friends.size())}})
                                                : Fill(text_, "profile.friends");
    y += ui.Section(title, x0, y, x1, 10) + 18;
    const std::string note = !p.friends_visible ? Fill(text_, "profile.friends.hidden", {{"name", p.name}})
                             : p.friends.empty() ? Fill(text_, "profile.friends.none")
                                                 : std::string();
    if (!note.empty()) {
        const auto lines = ui.Lines(kit::Weight::Regular, ui.theme.type.caption, note, x1 - x0 - 2 * ui.theme.m.row_pad);
        const float h = static_cast<float>(lines.size()) * ui.theme.type.caption_line + 48;
        ui.RectFill(x0, y, x1, y + h, pal.surface);
        ui.RectLine(x0, y, x1, y + h, pal.rule, 0, 1.5f);
        ui.Note(note, x0, y + 24, x1);
        return y + h - top;
    }
    const float pad = 12, list = static_cast<float>(p.friends.size()) * kFriendStep - (kFriendStep - kFriendRow) + 2 * pad;
    const float h = std::min(list, std::max(most, kFriendStep * 3 + 2 * pad));
    ui.RectFill(x0, y, x1, y + h, pal.surface);
    ui.RectLine(x0, y, x1, y + h, pal.rule, 0, 1.5f);
    kit::ScrollSpec spec;
    spec.edge = 30;
    spec.bleed = 0;
    const float off = ui.BeginScroll("profile.friends.list", kit::Rect{x0, y, x1, y + h}, spec);
    ui.BeginGroup("profile.friends");
    float ry = y + pad - off;
    for (const ProfileFriend &f : p.friends) ry += FriendRow(ui, f, x0 + pad, ry, x1 - pad - (list > h ? 14 : 0));
    ui.EndGroup();
    ui.EndScroll(list);
    return y + h - top;
}

// A friend: the face with the dot of what they do, the gamertag, and under it what they do (the game's picture beside
// a game they play).
float ProfilePage::FriendRow(kit::Ui &ui, const ProfileFriend &f, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const kit::Rect r{x0, y, x1, y + kFriendRow};
    if (cards::Card(ui, "profile.friend." + f.name, r, 0, 0, 14).activated) Open(f.name);
    kit::Art face;
    face.avatar = true;
    face.round = true;
    face.name = f.name;
    face.image = pictures_.Avatar(f.avatar).id;
    const float d = 60, ax = x0 + 12, ay = y + (kFriendRow - d) / 2;
    ui.DrawArt(face, ax, ay, d);
    std::string doing;
    uint32_t dot = 0;
    const core::games::GameDescriptor *game = nullptr;
    if (f.state == "playing") {
        doing = f.game_name.empty() ? Fill(text_, "friends.playing.unknown") : Fill(text_, "friends.playing", {{"game", f.game_name}});
        dot = pal.good;
        game = PortalGame(games_, f.game);
    } else if (f.state == "online") {
        doing = Fill(text_, "friends.state.online");
        dot = pal.accent;
    } else if (f.state == "offline") {
        doing = Fill(text_, "friends.state.offline");
    }
    if (dot) {
        ui.Disc(ax + d - 8, ay + d - 8, 10, pal.surface);
        ui.Disc(ax + d - 8, ay + d - 8, 6.5f, dot);
    }
    const float tx = ax + d + 18, tw = x1 - 12 - tx;
    if (doing.empty()) {
        ui.TextFit(kit::Weight::ExtraBold, 27, tx, y + (kFriendRow - 27 * kit::kLine) / 2, pal.text, f.name, tw);
        return kFriendStep;
    }
    ui.TextFit(kit::Weight::ExtraBold, 27, tx, y + 10, pal.text, f.name, tw);
    float sx = tx;
    const float sy = y + 48;
    if (const ui::Picture pic = game ? art_.Get(game->Id(), ArtKind::Square) : ui::Picture()) {
        ui.Image(pic.id, pic.w, pic.h, sx, sy + 2, sx + 24, sy + 26, 5);
        sx += 32;
    }
    const uint32_t colour = dot == pal.good ? Mix(pal.good, pal.text, 0.3f) : f.state == "offline" ? pal.text_faint : pal.text_muted;
    ui.TextFit(kit::Weight::Regular, 21, sx, sy, colour, doing, x1 - 12 - sx);
    return kFriendStep;
}

} // namespace infinity::ui
