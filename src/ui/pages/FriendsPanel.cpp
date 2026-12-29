#include "ui/pages/FriendsPanel.h"

#include <algorithm>

#include "ui/pages/PageText.h"

namespace infinity::ui {

using core::identity::FriendEntry;
using core::identity::FriendsSnapshot;
using core::identity::Invitation;

bool FriendsPanel::Frame(kit::Ui &ui) {
    const auto &pal = ui.theme.pal;
    const FriendsSnapshot s = friends_.Snapshot();
    // Y, Back or a tap beside the sheet close it (a modal of its own answers its Back first)
    if (ui.LayerDismissed(kLayer) || ui.Pressed(kit::Pad::Y) || ui.Pressed(kit::Pad::Back)) return false;
    kit::DrawerSpec drawer;
    drawer.id = kLayer;
    drawer.icon = "friends";
    drawer.title = Fill(text_, "home.friends");
    drawer.subtitle = Status(ui, s).first;
    drawer.width = 720;
    drawer.bottom = ui.H() - ui.theme.m.hint_bar;
    const kit::Rect area = ui.BeginDrawer(drawer);
    const float pad = 28, x0 = area.x0 + pad, x1 = area.x1 - pad;
    float y = area.y0 + ui.theme.m.header + 16; // the content goes under the drawer's header
    ui.BeginGroup("home.friends");
    if (s.phase == FriendsSnapshot::Phase::Off || (s.phase == FriendsSnapshot::Phase::Connecting && s.friends.empty())) {
        ui.Spinner((x0 + x1) / 2, y + 80, 40);
        ui.EndGroup();
        ui.EndDrawer();
        return true;
    }
    kit::TextSpec add;
    add.id = "friends.add";
    add.label = Fill(text_, "friends.add");
    add.placeholder = Fill(text_, "friends.add.placeholder");
    add.title = Fill(text_, "friends.add");
    add.rule = Fill(text_, "signin.gamertag.rule");
    add.charset = kit::Charset::Gamertag;
    add.min_length = 3;
    add.max_length = 16;
    add.field_width = 230;
    const kit::Reply added = ui.TextRow(add, &add_name_, x0 - 12, y, x1 + 12);
    if (added.changed && add_name_.size() >= 3) {
        friends_.Request(add_name_);
        add_name_.clear();
    }
    y += added.h + 8;
    if (!s.error_code.empty()) {
        const auto known = text_.Find("friends.error." + s.error_code);
        const std::string why = known ? std::string(*known) : Fill(text_, "friends.error.generic");
        y += ui.TextWrap(kit::Weight::SemiBold, ui.theme.type.caption, x0, y, pal.bad, why, x1 - x0, ui.theme.type.caption_line) + 8;
    }

    const float off = ui.BeginScroll("friends.list", kit::Rect{x0 - 16, y, x1 + 16, area.y1 - pad});
    const float top = y;
    y -= off;
    for (const Invitation &inv : s.invitations) y += Invited(ui, s, inv, x0, y, x1);
    for (const FriendEntry &f : s.incoming) y += Person(ui, f, "incoming", x0, y, x1);
    for (const FriendEntry &f : s.friends) y += Person(ui, f, "friend", x0, y, x1);
    for (const FriendEntry &f : s.outgoing) y += Person(ui, f, "outgoing", x0, y, x1);
    if (s.friends.empty() && s.incoming.empty() && s.outgoing.empty()) // nor an invitation: only friends send one
        y += ui.TextWrap(kit::Weight::Regular, ui.theme.type.caption, x0, y + 12, pal.text_muted, Fill(text_, "friends.none"), x1 - x0,
                         ui.theme.type.caption_line) + 24;
    ui.EndScroll(y + off - top);
    ui.EndGroup();
    ui.EndDrawer();
    Modals(ui);
    return true;
}

// What the sheet's header says at its right: online count, connecting, or offline.
std::pair<std::string, uint32_t> FriendsPanel::Status(kit::Ui &ui, const FriendsSnapshot &s) const {
    const auto &pal = ui.theme.pal;
    if (s.phase == FriendsSnapshot::Phase::Offline) return {Fill(text_, "friends.offline"), pal.warn};
    if (s.phase == FriendsSnapshot::Phase::Online) {
        const auto online = std::count_if(s.friends.begin(), s.friends.end(), [](const FriendEntry &f) { return f.state != FriendEntry::State::Offline; });
        return {Fill(text_, "friends.online", {{"count", std::to_string(online)}}), pal.text_muted};
    }
    return {Fill(text_, "friends.connecting"), pal.text_muted};
}
float FriendsPanel::Person(kit::Ui &ui, const FriendEntry &f, const std::string &kind, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    kit::RowSpec row;
    std::string body; // the card's, when it is not the row's second line
    row.id = "friends." + kind + "." + f.name;
    row.label = f.name;
    row.art.avatar = true;
    row.art.name = f.name;
    row.art.image = pictures_.Avatar(f.avatar_url).id;
    if (kind == "incoming") {
        row.subtitle = Fill(text_, "friends.wants");
        row.state = pal.accent;
    } else if (kind == "outgoing") {
        row.subtitle = Fill(text_, "friends.asked");
    } else if (f.state == FriendEntry::State::Playing) {
        const std::string game = GameName(f.game, f.game_name);
        row.subtitle = game.empty() ? Fill(text_, "friends.playing.unknown") : Fill(text_, "friends.playing", {{"game", game}});
        if (const std::string doing = Doing(f); !doing.empty()) body = doing + "\n" + row.subtitle, row.subtitle = doing + (game.empty() ? "" : " · " + game);
        row.state = pal.good;
    } else if (f.state == FriendEntry::State::Online) {
        row.subtitle = Fill(text_, "friends.state.online");
        row.state = pal.accent;
    } else {
        row.subtitle = Fill(text_, "friends.state.offline");
        row.alpha = 0.6f;
    }
    const kit::Reply r = ui.ActionRow(row, x0 - 12, y, x1 + 12);
    if (r.activated) {
        chosen_ = f.name;
        acts_.clear();
        kit::ModalSpec modal;
        modal.id = "friends.modal";
        modal.title = f.name;
        modal.body = kind == "incoming" ? Fill(text_, "friends.wants.body", {{"name", f.name}}) : body.empty() ? row.subtitle : body;
        const auto offer = [&](Act act, const char *words, kit::ButtonKind look) {
            kit::ModalAction action;
            action.label = Fill(text_, words);
            action.kind = look;
            modal.actions.push_back(action);
            acts_.push_back(act);
        };
        using Look = kit::ButtonKind;
        const bool playing = kind == "friend" && can_join && join && can_join(f);
        if (kind == "incoming") {
            offer(Act::Accept, "friends.accept", Look::Primary);
            offer(Act::Remove, "friends.decline", Look::Outline);
            if (open_profile) offer(Act::Profile, "profile.view", Look::Outline);
        } else {
            if (playing) offer(Act::Join, "game.room.join", Look::Primary);
            if (open_profile) offer(Act::Profile, "profile.view", playing ? Look::Outline : Look::Primary);
            offer(Act::Remove, kind == "outgoing" ? "friends.cancel_request" : "friends.remove", Look::Danger);
        }
        modal.bottom = Fill(text_, "hint.back");
        ui.OpenModal(modal);
    }
    return r.h;
}

std::string FriendsPanel::Doing(const FriendEntry &f) const {
    return f.detail.key.empty() || !texts_of ? "" : core::identity::WordsOf(texts_of(f.game).get(), "activity", f.detail, f.name);
}

std::string FriendsPanel::Called(const Invitation &inv) const {
    return inv.say.key.empty() || !texts_of ? "" : core::identity::WordsOf(texts_of(inv.game).get(), "notice", inv.say, inv.from);
}

std::string FriendsPanel::Words(const Invitation &inv) const {
    const std::string name = GameName(inv.game, inv.game_name);
    return Fill(text_, "friends.invites", {{"game", name.empty() ? inv.game : name}});
}

float FriendsPanel::Invited(kit::Ui &ui, const FriendsSnapshot &s, const Invitation &inv, float x0, float y, float x1) {
    kit::RowSpec row;
    row.id = "friends.invited." + inv.from + "." + inv.game;
    row.label = inv.from;
    row.subtitle = Words(inv);
    const std::string called = Called(inv);
    if (!called.empty()) row.captions.push_back({called, 0}); // it may take two lines
    row.state = ui.theme.pal.accent;
    row.art.avatar = true;
    row.art.name = inv.from;
    for (const FriendEntry &f : s.friends)
        if (f.name == inv.from) row.art.image = pictures_.Avatar(f.avatar_url).id;
    const kit::Reply r = ui.ActionRow(row, x0 - 12, y, x1 + 12);
    if (r.activated) {
        chosen_ = inv.from;
        invitation_ = inv;
        acts_.clear();
        kit::ModalSpec modal;
        modal.id = "friends.modal";
        modal.title = inv.from;
        modal.body = called.empty() ? row.subtitle : called + "\n" + row.subtitle;
        const auto offer = [&](Act act, const char *words) {
            kit::ModalAction action;
            action.label = Fill(text_, words);
            action.kind = acts_.empty() ? kit::ButtonKind::Primary : kit::ButtonKind::Outline;
            modal.actions.push_back(action);
            acts_.push_back(act);
        };
        if (can_answer && answer && can_answer(inv)) offer(Act::Answer, "game.room.join");
        if (open_profile) offer(Act::Profile, "profile.view");
        modal.bottom = Fill(text_, "hint.back");
        ui.OpenModal(modal);
    }
    return r.h;
}

void FriendsPanel::Modals(kit::Ui &ui) {
    const auto r = ui.PollModal("friends.modal");
    if (r.state == kit::ModalResult::Action && r.index >= 0 && static_cast<size_t>(r.index) < acts_.size()) Do(acts_[static_cast<size_t>(r.index)]);
}

void FriendsPanel::Do(Act act) {
    switch (act) {
    case Act::Profile: return open_profile(chosen_);
    case Act::Accept: return friends_.Accept(chosen_);
    case Act::Remove: return friends_.Remove(chosen_);
    case Act::Answer: return answer(invitation_);
    case Act::Join: break;
    }
    const FriendsSnapshot now = friends_.Snapshot(); // where they are by now
    const auto f = std::find_if(now.friends.begin(), now.friends.end(), [this](const FriendEntry &e) { return e.name == chosen_; });
    if (f != now.friends.end() && can_join(*f)) join(*f);
}

} // namespace infinity::ui
