#include "ui/pages/welcome/DiscordStep.h"

#include <algorithm>

#include "ui/pages/PageText.h"

namespace infinity::ui {

namespace {

using Phase = core::identity::SignInSnapshot::Phase;

constexpr uint32_t kDiscordBlurple = 0xFF5865F2;
constexpr float kQr = 300;

} // namespace

bool DiscordStep::Poll() {
    const Snapshot s = signin_.Snapshot();
    if (s.phase == Phase::SignedIn) return true;
    if (s.revision != seen_revision_) {
        seen_revision_ = s.revision;
        if (s.phase == Phase::Choosing && gamertag_.empty()) gamertag_ = s.suggested;
        // the sign-in page opens by itself in the browser, once per code; the button opens it again
        if ((s.phase == Phase::Waiting || s.phase == Phase::Confirming) && !s.url.empty() && s.url != opened_url_) {
            opened_url_ = s.url;
            app_.OpenUrl(s.url);
        }
    }
    return false;
}

bool DiscordStep::Busy() const {
    const Phase phase = signin_.Snapshot().phase;
    return phase != Phase::SignedOut && phase != Phase::SignedIn;
}

float DiscordStep::Frame(kit::Ui &ui, float x0, float y, float x1, float) {
    const Snapshot s = signin_.Snapshot();
    const float cx = (x0 + x1) / 2;
    switch (s.phase) {
    case Phase::SignedOut: return Start(ui, s, x0, y, x1);
    case Phase::Starting: return Wait(ui, T("signin.connecting"), cx, y);
    case Phase::Finishing: return Wait(ui, T("signin.finishing"), cx, y);
    case Phase::Waiting:
    case Phase::Confirming: return Code(ui, s, cx, y);
    case Phase::Choosing: return Choose(ui, s, x0, y, x1);
    case Phase::SignedIn: break;
    }
    return 0;
}

// Discord's mark, what the sign-in is for, the button, and where it signs in.
float DiscordStep::Start(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1) {
    const float top = y, cx = (x0 + x1) / 2, mark = 104;
    ui.Disc(cx, y + mark / 2, mark / 2, kDiscordBlurple);
    ui.IconFill("brand.discord", cx - 28, y + mark / 2 - 28, 56, 0xFFFFFFFF, kDiscordBlurple);
    y += mark + 32;
    y += welcome::Heading(ui, T("signin.title"), T("signin.how"), x0, y, x1) + 44;

    kit::ButtonSpec button;
    button.id = "signin.discord";
    button.label = T("signin.button");
    button.kind = kit::ButtonKind::Primary;
    button.icon = "globe";
    button.is_default = true;
    button.width = std::min(x1 - x0, 620.0f);
    if (ui.Button(button, cx - button.width / 2, y).activated) signin_.BeginDiscord();
    y += button.height + 28;
    if (const float e = ErrorLine(ui, s, cx, y, button.width); e > 0) y += e + 24;
    y += Provider(ui, cx, y + 8) + 8;
    return y - top;
}

float DiscordStep::Wait(kit::Ui &ui, std::string_view label, float cx, float y) {
    ui.Spinner(cx, y + 120, 64);
    const std::string text(label);
    const float em = ui.theme.type.heading, w = ui.TextWidth(kit::Weight::SemiBold, em, text);
    ui.Text(kit::Weight::SemiBold, em, cx - w / 2, y + 190, ui.theme.pal.text, text);
    return 190 + em * kit::kLine;
}

// The QR code beside the code and what to do with it, then Open in browser and Cancel, centred as one block.
float DiscordStep::Code(kit::Ui &ui, const Snapshot &s, float cx, float y) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    if (s.url != qr_url_) qr_url_ = s.url, qr_ = core::identity::QrCode::Encode(s.url);

    const float text_w = 520, x = cx - (kQr + 56 + text_w) / 2;
    DrawQr(ui, x, y, kQr);
    const float tx = x + kQr + 56;
    ui.Text(kit::Weight::Regular, type.caption, tx, y, pal.text_muted, T("signin.your_code"));
    ui.Text(kit::Weight::ExtraBold, 72, tx, y + 40, pal.text, s.code);
    float ty = y + 40 + 72 * kit::kLine + 10;
    const std::string step = T(s.phase == Phase::Confirming ? "signin.confirm" : "signin.steps");
    ty += ui.TextWrap(kit::Weight::Regular, type.body, tx, ty, pal.text_muted, step, text_w, type.body_line);
    if (s.offline) ui.TextWrap(kit::Weight::SemiBold, type.caption, tx, ty + 12, pal.warn, T("signin.retrying"), text_w, type.caption_line);

    const float by = y + kQr + 48;
    kit::ButtonSpec open;
    open.id = "signin.open";
    open.label = T("signin.open_browser");
    open.icon = "globe";
    open.kind = kit::ButtonKind::Primary;
    open.is_default = true;
    kit::ButtonSpec cancel;
    cancel.id = "signin.cancel";
    cancel.label = T("common.cancel");
    const float open_w = ui.ButtonWidth(open), bx = cx - (open_w + 24 + ui.ButtonWidth(cancel)) / 2;
    if (ui.Button(open, bx, by).activated) app_.OpenUrl(s.url);
    if (ui.Button(cancel, bx + open_w + 24, by).activated) signin_.Cancel();
    return kQr + 48 + open.height;
}

// A new Discord account's gamertag.
float DiscordStep::Choose(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1) {
    const float top = y, cx = (x0 + x1) / 2, half = std::min((x1 - x0) / 2, 420.0f);
    const std::string hello = Fill(text_, "signin.choose.body", {{"name", s.discord_name.empty() ? s.suggested : s.discord_name}});
    y += welcome::Heading(ui, T("signin.choose.title"), hello, x0, y, x1) + 36;

    kit::TextSpec field;
    field.id = "signin.gamertag";
    field.label = T("signin.gamertag");
    field.title = T("signin.choose.title");
    field.rule = T("signin.gamertag.rule");
    field.charset = kit::Charset::Gamertag;
    field.min_length = 3;
    field.max_length = 16;
    field.field_width = 420;
    ui.TextRow(field, &gamertag_, cx - half, y, cx + half);
    y += ui.theme.m.row + 16;
    if (const float e = ErrorLine(ui, s, cx, y, 2 * half); e > 0) y += e + 20;

    kit::ButtonSpec go;
    go.id = "signin.continue";
    go.label = T("signin.continue");
    go.kind = kit::ButtonKind::Primary;
    go.is_default = true;
    go.enabled = gamertag_.size() >= 3;
    kit::ButtonSpec cancel;
    cancel.id = "signin.cancel";
    cancel.label = T("common.cancel");
    const float go_w = ui.ButtonWidth(go), bx = cx - (go_w + 24 + ui.ButtonWidth(cancel)) / 2;
    if (ui.Button(go, bx, y).activated) signin_.ChooseGamertag(gamertag_);
    if (ui.Button(cancel, bx + go_w + 24, y).activated) signin_.Cancel();
    y += go.height;
    return y - top;
}

// "Signing in with id.infinitymp.dev · Change", centred on cx: a community one marked, its tip saying so. Its height.
float DiscordStep::Provider(kit::Ui &ui, float cx, float y) {
    const auto &pal = ui.theme.pal;
    const std::string identity = endpoints_.Identity();
    std::string host = identity;
    if (const size_t at = host.find("://"); at != std::string::npos) host = host.substr(at + 3);
    const bool community = !core::online::IsOfficialIdentity(identity);
    const std::string using_text = Fill(text_, "signin.provider", {{"service", host}});
    const std::string change = T("signin.provider.change");
    const float em = 24, line = em * kit::kLine;
    const float using_w = ui.TextWidth(kit::Weight::Regular, em, using_text), change_w = ui.TextWidth(kit::Weight::Bold, em, change);
    const float x0 = cx - (44 + using_w + 18 + change_w) / 2;
    ui.Icon(community ? "warning" : "shield", x0, y + 4, 30, community ? pal.warn : pal.text_faint, 2.2f);
    ui.Text(kit::Weight::Regular, em, x0 + 44, y + 2, community ? pal.warn : pal.text_muted, using_text);
    // "Change", a link
    const float lx = x0 + 44 + using_w + 18;
    const kit::Rect r{lx - 12, y - 6, lx + change_w + 12, y + line + 6};
    const kit::Reply reply = ui.Stop("signin.provider", r);
    if (reply.focused) ui.FocusRing(r.x0, r.y0, r.x1, r.y1, 12, 0, ui.theme.m.ring);
    ui.HoverFill("signin.provider", r.x0, r.y0, r.x1, r.y1, 12);
    ui.Text(kit::Weight::Bold, em, lx, y + 2, pal.accent, change);
    ui.RectFill(lx, y + line, lx + change_w, y + line + 2, pal.accent);
    if (community) ui.ShowTip(Fill(text_, "launcher.settings.community.tip", {{"service", identity}}), kit::Rect{x0, y, lx - 18, y + 34});
    if (reply.activated) {
        kit::KeyboardSpec k;
        k.owner = "signin.provider";
        k.title = T("launcher.settings.identity");
        k.rule = T("launcher.settings.identity.caption");
        k.text = identity;
        k.max_length = 200;
        ui.OpenKeyboard(k);
    }
    if (const kit::KeyboardResult typed = ui.PollKeyboard("signin.provider"); typed.state == kit::KeyboardResult::Accepted) {
        const std::string url = core::online::NormalizeServiceUrl(typed.text.empty() ? std::string(core::online::OfficialIdentity()) : typed.text);
        if (url.empty()) {
            kit::ToastSpec toast;
            toast.title = T("launcher.settings.invalid");
            toast.icon = "warning";
            toast.kind = kit::ToastKind::Warning;
            ui.Toast(toast);
        } else if (url != identity) {
            pending_identity_ = url;
            kit::ModalSpec modal;
            modal.id = "signin.restart";
            modal.title = T("launcher.settings.restart.title");
            modal.body = Fill(text_, "launcher.settings.restart.body", {{"service", url}});
            kit::ModalAction restart;
            restart.label = T("launcher.settings.restart.confirm");
            restart.kind = kit::ButtonKind::Primary;
            modal.actions = {restart};
            modal.bottom = T("common.cancel");
            ui.OpenModal(modal);
        }
    }
    if (const auto answer = ui.PollModal("signin.restart"); answer.state == kit::ModalResult::Action && answer.index == 0) {
        endpoints_.SetIdentity(pending_identity_);
        app_.RequestRestart();
    }
    return line + 6;
}

void DiscordStep::DrawQr(kit::Ui &ui, float x, float y, float size) {
    ui.RectFill(x, y, x + size, y + size, 0xFFFFFFFF, 18);
    const int n = qr_.Size();
    if (n == 0) return;
    const float quiet = 18;
    const float cell = (size - 2 * quiet) / static_cast<float>(n);
    for (int row = 0; row < n; ++row)
        for (int col = 0; col < n; ++col)
            if (qr_.Dark(col, row)) {
                const float mx = x + quiet + static_cast<float>(col) * cell, my = y + quiet + static_cast<float>(row) * cell;
                ui.RectFill(mx, my, mx + cell + 0.5f, my + cell + 0.5f, 0xFF111111);
            }
}

// Why the sign-in stopped, centred on cx within max: the warning beside it. Its height (0: nothing went wrong).
float DiscordStep::ErrorLine(kit::Ui &ui, const Snapshot &s, float cx, float y, float max) {
    const std::string text = ErrorText(s);
    if (text.empty()) return 0;
    const auto &type = ui.theme.type;
    const float text_max = max - 46;
    const std::vector<std::string> lines = ui.Lines(kit::Weight::SemiBold, type.caption, text, text_max);
    float w = 0;
    for (const std::string &l : lines) w = std::max(w, ui.TextWidth(kit::Weight::SemiBold, type.caption, l));
    const float x = cx - (46 + w) / 2;
    ui.Icon("warning", x, y + 2, 32, ui.theme.pal.bad, 2.4f);
    return ui.TextWrap(kit::Weight::SemiBold, type.caption, x + 46, y, ui.theme.pal.bad, text, text_max, type.caption_line);
}

std::string DiscordStep::ErrorText(const Snapshot &s) const {
    if (s.error_code.empty() && s.error.empty()) return {};
    if (!s.error_code.empty()) {
        if (const auto known = text_.Find("signin.error." + s.error_code)) return std::string(*known);
    }
    return s.error.empty() ? T("signin.error.generic") : s.error;
}

} // namespace infinity::ui
