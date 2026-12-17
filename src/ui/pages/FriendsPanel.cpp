#include "ui/pages/FriendsPanel.h"

#include <algorithm>

#include "ui/pages/PageText.h"

namespace infinity::ui {

using core::identity::FriendEntry;
using core::identity::FriendsSnapshot;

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
    for (const FriendEntry &f : s.incoming) y += Person(ui, f, "incoming", x0, y, x1);
    for (const FriendEntry &f : s.friends) y += Person(ui, f, "friend", x0, y, x1);
    for (const FriendEntry &f : s.outgoing) y += Person(ui, f, "outgoing", x0, y, x1);
    if (s.friends.empty() && s.incoming.empty() && s.outgoing.empty())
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
        row.subtitle = f.game_name.empty() ? Fill(text_, "friends.playing.unknown") : Fill(text_, "friends.playing", {{"game", f.game_name}});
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
        kit::ModalSpec modal;
        modal.id = "friends.modal." + kind;
        modal.title = f.name;
        kit::ModalAction first;
        kit::ModalAction profile;
        profile.label = Fill(text_, "profile.view");
        if (kind == "incoming") {
            modal.body = Fill(text_, "friends.wants.body", {{"name", f.name}});
            first.label = Fill(text_, "friends.accept");
            first.kind = kit::ButtonKind::Primary;
            kit::ModalAction no;
            no.label = Fill(text_, "friends.decline");
            modal.actions = {first, no};
            if (open_profile) modal.actions.push_back(profile); // last: Accept stays the first
        } else {
            modal.body = row.subtitle;
            first.label = Fill(text_, kind == "outgoing" ? "friends.cancel_request" : "friends.remove");
            first.kind = kit::ButtonKind::Danger;
            modal.actions = {first};
            if (open_profile) {
                profile.kind = kit::ButtonKind::Primary;
                modal.actions.insert(modal.actions.begin(), profile);
            }
        }
        modal.bottom = Fill(text_, "hint.back");
        ui.OpenModal(modal);
    }
    return r.h;
}

void FriendsPanel::Modals(kit::Ui &ui) {
    // with a profile to open: last in a request's modal, first in the others'
    const bool profiles = static_cast<bool>(open_profile);
    if (const auto r = ui.PollModal("friends.modal.incoming"); r.state == kit::ModalResult::Action) {
        if (r.index == 0) friends_.Accept(chosen_);
        else if (r.index == 1) friends_.Remove(chosen_);
        else if (profiles) open_profile(chosen_);
    }
    for (const char *id : {"friends.modal.friend", "friends.modal.outgoing"}) {
        const auto r = ui.PollModal(id);
        if (r.state != kit::ModalResult::Action) continue;
        if (profiles && r.index == 0) open_profile(chosen_);
        else friends_.Remove(chosen_);
    }
}

} // namespace infinity::ui
