#include "ui/pages/SignInPage.h"

#include <algorithm>

#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

namespace {

using Phase = core::identity::SignInSnapshot::Phase;

std::string Replace(std::string text, std::string_view token, std::string_view value) {
    if (const auto at = text.find(token); at != std::string::npos) text.replace(at, token.size(), value);
    return text;
}

} // namespace

SignInPage::SignInPage(core::identity::ISignIn &signin, INavigator &navigator, IAppControl &app, IBrandArt &brand, core::online::IEndpoints &endpoints,
                       const core::i18n::ITextCatalog &text)
    : signin_(signin), navigator_(navigator), app_(app), brand_(brand), endpoints_(endpoints), text_(text) {}

bool SignInPage::OnBack() {
    const auto s = signin_.Snapshot();
    if (s.phase != Phase::SignedOut && s.phase != Phase::SignedIn) signin_.Cancel();
    return true; // nothing under this page: Back never leaves it
}

void SignInPage::Frame(kit::Ui &ui) {
    const Snapshot s = signin_.Snapshot();
    if (s.phase == Phase::SignedIn) {
        if (!left_) navigator_.Reset("home"), left_ = true;
        return;
    }
    if (s.revision != seen_revision_) {
        seen_revision_ = s.revision;
        if (s.phase == Phase::Choosing && gamertag_.empty()) gamertag_ = s.suggested;
        // the sign-in page opens by itself in the browser, once per code; the button opens it again
        if ((s.phase == Phase::Waiting || s.phase == Phase::Confirming) && !s.url.empty() && s.url != opened_url_) {
            opened_url_ = s.url;
            app_.OpenUrl(s.url);
        }
    }

    const auto &m = ui.theme.m;
    const float mid = ui.W() * 0.46f;
    Welcome(ui, m.margin + 40, mid - 40);
    Card(ui, s, mid + 20, 150, ui.W() - m.margin - 20, ui.H() - m.hint_bar - 70);
    if (s.phase == Phase::SignedOut) Provider(ui, m.margin + 40, ui.H() - m.hint_bar - 70 - 56);

    std::vector<kit::Hint> hints = {{kit::Pad::Accept, T("hint.select")}};
    if (s.phase != Phase::SignedOut) hints.insert(hints.begin(), {kit::Pad::Back, T("hint.cancel")});
    ui.HintBar(hints);
}

void SignInPage::Welcome(kit::Ui &ui, float x0, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    float y = 230;
    ui.Text(kit::Weight::Regular, type.heading, x0, y, pal.accent, T("signin.welcome"));
    y += type.heading * kit::kLine + 6;
    // the logo beside the name, as on Home
    float name_x = x0 - 4;
    if (const Picture logo = brand_.Logo()) {
        const float size = 116;
        ui.Image(logo.id, logo.w, logo.h, x0 - 6, y + (96 * kit::kLine - size) / 2, x0 - 6 + size, y + (96 * kit::kLine + size) / 2);
        name_x = x0 + size + 14;
    }
    ui.Text(kit::Weight::ExtraBold, 96, name_x, y, pal.text, T("app.name"));
    y += 96 * kit::kLine + 24;
    y += ui.TextWrap(kit::Weight::Regular, type.body, x0, y, pal.text_muted, T("signin.pitch"), x1 - x0, type.body_line) + 36;
    static const char *const kPoints[] = {"signin.point.one", "signin.point.games", "signin.point.friends"};
    for (const char *key : kPoints) {
        ui.Icon("check", x0, y + 4, 34, pal.good, 2.6f);
        y += ui.TextWrap(kit::Weight::SemiBold, type.body, x0 + 54, y, pal.text, T(key), x1 - x0 - 54, type.body_line) + 18;
    }
}

void SignInPage::Provider(kit::Ui &ui, float x0, float y) {
    const auto &pal = ui.theme.pal;
    const std::string identity = endpoints_.Identity();
    std::string host = identity;
    if (const size_t at = host.find("://"); at != std::string::npos) host = host.substr(at + 3);
    const bool community = !core::online::IsOfficialIdentity(identity);
    const std::string using_text = Replace(T("signin.provider"), "{service}", host);
    ui.Icon(community ? "warning" : "shield", x0, y + 4, 30, community ? pal.warn : pal.text_faint, 2.2f);
    ui.Text(kit::Weight::Regular, 24, x0 + 44, y + 2, community ? pal.warn : pal.text_muted, using_text);
    // "Change", a link
    const std::string change = T("signin.provider.change");
    const float cx = x0 + 44 + ui.TextWidth(kit::Weight::Regular, 24, using_text) + 18, cw = ui.TextWidth(kit::Weight::Bold, 24, change);
    const kit::Rect r{cx - 12, y - 6, cx + cw + 12, y + 24 * kit::kLine + 6};
    const kit::Reply reply = ui.Stop("signin.provider", r);
    if (reply.focused) ui.FocusRing(r.x0, r.y0, r.x1, r.y1, 12, 0, ui.theme.m.ring);
    ui.HoverFill("signin.provider", r.x0, r.y0, r.x1, r.y1, 12);
    ui.Text(kit::Weight::Bold, 24, cx, y + 2, pal.accent, change);
    ui.RectFill(cx, y + 24 * kit::kLine, cx + cw, y + 24 * kit::kLine + 2, pal.accent);
    if (community) ui.ShowTip(Replace(T("launcher.settings.community.tip"), "{service}", identity), kit::Rect{x0, y, cx - 18, y + 34});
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
        const std::string url = core::online::NormalizeServiceUrl(typed.text.empty() ? std::string(core::online::kOfficialIdentity) : typed.text);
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
            modal.body = Replace(T("launcher.settings.restart.body"), "{service}", url);
            kit::ModalAction restart;
            restart.label = T("launcher.settings.restart.confirm");
            restart.kind = kit::ButtonKind::Primary;
            modal.actions = {restart};
            modal.bottom = T("common.cancel");
            ui.OpenModal(modal);
        }
    }
    if (const auto r2 = ui.PollModal("signin.restart"); r2.state == kit::ModalResult::Action && r2.index == 0) {
        endpoints_.SetIdentity(pending_identity_);
        app_.RequestRestart();
    }
}

void SignInPage::Card(kit::Ui &ui, const Snapshot &s, float x0, float y0, float x1, float y1) {
    const auto &pal = ui.theme.pal;
    ui.RectFill(x0, y0, x1, y1, pal.surface, ui.theme.m.radius_sheet);
    const float pad = 64;
    const float cx0 = x0 + pad, cx1 = x1 - pad, top = y0 + pad;
    switch (s.phase) {
    case Phase::SignedOut: Start(ui, s, cx0, top, cx1); break;
    case Phase::Starting: Busy(ui, T("signin.connecting"), cx0, top, cx1); break;
    case Phase::Finishing: Busy(ui, T("signin.finishing"), cx0, top, cx1); break;
    case Phase::Waiting:
    case Phase::Confirming: Code(ui, s, cx0, top, cx1); break;
    case Phase::Choosing: Choose(ui, s, cx0, top, cx1); break;
    case Phase::SignedIn: break;
    }
}

void SignInPage::Start(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    ui.Icon("user", x0, y, 64, pal.accent, 2.4f);
    y += 96;
    ui.Text(kit::Weight::Bold, type.title, x0, y, pal.text, T("signin.title"));
    y += type.title * kit::kLine + 16;
    y += ui.TextWrap(kit::Weight::Regular, type.body, x0, y, pal.text_muted, T("signin.how"), x1 - x0, type.body_line) + 40;
    kit::ButtonSpec button;
    button.id = "signin.discord";
    button.label = T("signin.button");
    button.kind = kit::ButtonKind::Primary;
    button.icon = "globe";
    button.is_default = true;
    button.width = x1 - x0;
    if (ui.Button(button, x0, y).activated) signin_.BeginDiscord();
    y += button.height + 28;
    ErrorLine(ui, s, x0, y, x1);
}

void SignInPage::Busy(kit::Ui &ui, std::string_view label, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const float cx = (x0 + x1) / 2;
    ui.Spinner(cx, y + 160, 64);
    const std::string text(label);
    const float w = ui.TextWidth(kit::Weight::SemiBold, ui.theme.type.heading, text);
    ui.Text(kit::Weight::SemiBold, ui.theme.type.heading, cx - w / 2, y + 230, pal.text, text);
}

void SignInPage::Code(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    if (s.url != qr_url_) qr_url_ = s.url, qr_ = core::identity::QrCode::Encode(s.url);

    const float qr_size = 300;
    DrawQr(ui, x0, y, qr_size);
    const float tx = x0 + qr_size + 56;
    ui.Text(kit::Weight::Regular, type.caption, tx, y, pal.text_muted, T("signin.your_code"));
    ui.Text(kit::Weight::ExtraBold, 72, tx, y + 40, pal.text, s.code);
    float ty = y + 40 + 72 * kit::kLine + 10;
    const std::string step = T(s.phase == Phase::Confirming ? "signin.confirm" : "signin.steps");
    ty += ui.TextWrap(kit::Weight::Regular, type.body, tx, ty, pal.text_muted, step, x1 - tx, type.body_line);
    if (s.offline) ui.TextWrap(kit::Weight::SemiBold, type.caption, tx, ty + 12, pal.warn, T("signin.retrying"), x1 - tx, type.caption_line);

    float by = y + qr_size + 56;
    kit::ButtonSpec open;
    open.id = "signin.open";
    open.label = T("signin.open_browser");
    open.icon = "globe";
    open.kind = kit::ButtonKind::Primary;
    open.is_default = true;
    if (ui.Button(open, x0, by).activated) app_.OpenUrl(s.url);
    kit::ButtonSpec cancel;
    cancel.id = "signin.cancel";
    cancel.label = T("common.cancel");
    if (ui.Button(cancel, x0 + ui.ButtonWidth(open) + 24, by).activated) signin_.Cancel();
}

void SignInPage::Choose(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1) {
    const auto &pal = ui.theme.pal;
    const auto &type = ui.theme.type;
    ui.Text(kit::Weight::Bold, type.title, x0, y, pal.text, T("signin.choose.title"));
    y += type.title * kit::kLine + 16;
    const std::string hello = Replace(T("signin.choose.body"), "{name}", s.discord_name.empty() ? s.suggested : s.discord_name);
    y += ui.TextWrap(kit::Weight::Regular, type.body, x0, y, pal.text_muted, hello, x1 - x0, type.body_line) + 32;

    kit::TextSpec field;
    field.id = "signin.gamertag";
    field.label = T("signin.gamertag");
    field.title = T("signin.choose.title");
    field.rule = T("signin.gamertag.rule");
    field.charset = kit::Charset::Gamertag;
    field.min_length = 3;
    field.max_length = 16;
    ui.TextRow(field, &gamertag_, x0 - 20, y, x1 + 20);
    y += ui.theme.m.row + 12;
    y += ErrorLine(ui, s, x0, y, x1) + 20;

    kit::ButtonSpec go;
    go.id = "signin.continue";
    go.label = T("signin.continue");
    go.kind = kit::ButtonKind::Primary;
    go.is_default = true;
    go.enabled = gamertag_.size() >= 3;
    if (ui.Button(go, x0, y).activated) signin_.ChooseGamertag(gamertag_);
    kit::ButtonSpec cancel;
    cancel.id = "signin.cancel";
    cancel.label = T("common.cancel");
    if (ui.Button(cancel, x0 + ui.ButtonWidth(go) + 24, y).activated) signin_.Cancel();
}

void SignInPage::DrawQr(kit::Ui &ui, float x, float y, float size) {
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

float SignInPage::ErrorLine(kit::Ui &ui, const Snapshot &s, float x0, float y, float x1) {
    const std::string text = ErrorText(s);
    if (text.empty()) return 0;
    ui.Icon("warning", x0, y + 2, 32, ui.theme.pal.bad, 2.4f);
    return ui.TextWrap(kit::Weight::SemiBold, ui.theme.type.caption, x0 + 46, y, ui.theme.pal.bad, text, x1 - x0 - 46, ui.theme.type.caption_line);
}

std::string SignInPage::ErrorText(const Snapshot &s) const {
    if (s.error_code.empty() && s.error.empty()) return {};
    if (!s.error_code.empty()) {
        if (const auto known = text_.Find("signin.error." + s.error_code)) return std::string(*known);
    }
    return s.error.empty() ? T("signin.error.generic") : s.error;
}

} // namespace infinity::ui
