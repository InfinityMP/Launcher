#include "ui/pages/FriendsPanel.h"

#include <algorithm>

#include "ui/pages/PageText.h"

namespace infinity::ui {

using core::identity::FriendEntry;
using core::identity::FriendsSnapshot;

void FriendsPanel::Frame(kit::Ui &ui, const kit::Rect &area) {
    const auto &pal = ui.theme.pal;
    const FriendsSnapshot s = friends_.Snapshot();
    ui.RectFill(area.x0, area.y0, area.x1, area.y1, pal.surface, ui.theme.m.radius_sheet);
    const float pad = 28, x0 = area.x0 + pad, x1 = area.x1 - pad;
    float y = area.y0 + pad;
    y += Header(ui, s, x0, y, x1);

    ui.BeginGroup("home.friends");
    if (s.phase == FriendsSnapshot::Phase::Off || (s.phase == FriendsSnapshot::Phase::Connecting && s.friends.empty())) {
        ui.Spinner((x0 + x1) / 2, y + 80, 40);
        ui.EndGroup();
        return;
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
    Modals(ui);
}

float FriendsPanel::Header(kit::Ui &ui, const FriendsSnapshot &s, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    ui.Text(kit::Weight::Bold, type.heading, x0, y, pal.text, Fill(text_, "home.friends"));
    std::string right;
    uint32_t colour = pal.text_muted;
    if (s.phase == FriendsSnapshot::Phase::Offline) right = Fill(text_, "friends.offline"), colour = pal.warn;
    else if (s.phase == FriendsSnapshot::Phase::Online) {
        const auto online = std::count_if(s.friends.begin(), s.friends.end(), [](const FriendEntry &f) { return f.state != FriendEntry::State::Offline; });
        right = Fill(text_, "friends.online", {{"count", std::to_string(online)}});
    } else {
        right = Fill(text_, "friends.connecting");
    }
    const float w = ui.TextWidth(kit::Weight::SemiBold, type.caption, right);
    ui.Text(kit::Weight::SemiBold, type.caption, x1 - w, y + (type.heading - type.caption) * kit::kLine / 2, colour, right);
    return type.heading * kit::kLine + 16;
}

float FriendsPanel::Person(kit::Ui &ui, const FriendEntry &f, const std::string &kind, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    kit::RowSpec row;
    row.id = "friends." + kind + "." + f.name;
    row.label = f.name;
    row.art.avatar = true;
    row.art.name = f.name;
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
        if (kind == "incoming") {
            modal.body = Fill(text_, "friends.wants.body", {{"name", f.name}});
            first.label = Fill(text_, "friends.accept");
            first.kind = kit::ButtonKind::Primary;
            kit::ModalAction no;
            no.label = Fill(text_, "friends.decline");
            modal.actions = {first, no};
        } else {
            modal.body = row.subtitle;
            first.label = Fill(text_, kind == "outgoing" ? "friends.cancel_request" : "friends.remove");
            first.kind = kit::ButtonKind::Danger;
            modal.actions = {first};
        }
        modal.bottom = Fill(text_, "hint.back");
        ui.OpenModal(modal);
    }
    return r.h;
}

void FriendsPanel::Modals(kit::Ui &ui) {
    if (const auto r = ui.PollModal("friends.modal.incoming"); r.state == kit::ModalResult::Action) {
        if (r.index == 0) friends_.Accept(chosen_);
        else friends_.Remove(chosen_);
    }
    for (const char *id : {"friends.modal.friend", "friends.modal.outgoing"})
        if (const auto r = ui.PollModal(id); r.state == kit::ModalResult::Action && r.index == 0) friends_.Remove(chosen_);
}

} // namespace infinity::ui
