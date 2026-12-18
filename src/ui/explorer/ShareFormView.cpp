#include "ui/explorer/ShareFormView.h"

#include <algorithm>

using namespace kit;

namespace infinity::ui {

namespace {

constexpr const char *kLayer = "ex.share";

std::string Fill(const std::string &fmt, const std::string &arg) {
    const size_t at = fmt.find("%s");
    return at == std::string::npos ? fmt : fmt.substr(0, at) + arg + fmt.substr(at + 2);
}

} // namespace

std::string ShareFormProblemText(core::shares::FormProblem p, const ExplorerText &text) {
    switch (p) {
    case core::shares::FormProblem::None: return "";
    case core::shares::FormProblem::NoServer: return text.share_no_server;
    case core::shares::FormProblem::BadServer: return text.share_bad_server;
    case core::shares::FormProblem::BadPort: return text.share_bad_port;
    case core::shares::FormProblem::NoUser: return text.share_no_user;
    case core::shares::FormProblem::BadShare: return text.share_bad_share;
    }
    return "";
}

ShareFormOut share_form_view(Ui &ui, ExplorerState::ShareFormState &st, const ExplorerText &text, bool port_settable, bool passwords_last, float bottom,
                             std::vector<Hint> &hints) {
    ShareFormOut out;
    hints.push_back({Pad::Back, text.share_cancel});
    hints.push_back({Pad::Accept, ui.strings.ok});
    if (ui.LayerDismissed(kLayer) || ui.Pressed(Pad::Back)) {
        out.close = true;
        return out;
    }
    const auto &m = ui.theme.m;
    const Palette &p = ui.theme.pal;
    core::shares::ShareForm &f = st.form;
    DrawerSpec spec;
    spec.id = kLayer;
    spec.icon = "server";
    spec.title = st.editing.empty() ? text.share_title : text.share_edit;
    spec.width = std::min(1160.0f, ui.W() - 2 * m.margin);
    spec.bottom = bottom;
    const float pad = 40;
    spec.height = m.header + 24 + (st.height > 0 ? st.height : 1000) + pad;
    const Rect area = ui.BeginDrawer(spec);
    const float x0 = area.x0 + 52, x1 = area.x1 - 52, top = area.y0 + m.header + 24;
    ui.BeginGroup("ex.share.group");
    const float off = ui.BeginScroll("ex.share.scroll", Rect{x0 - 24, top, x1 + 24, area.y1 - pad});
    float y = top - off;
    const float rx0 = x0 - 12, rx1 = x1 + 12;
    auto field = [&](const char *id, const std::string &label, const std::string &placeholder, std::string *value, int max, Charset charset, bool password) {
        TextSpec t;
        t.id = id, t.label = label, t.placeholder = placeholder;
        t.max_length = max, t.charset = charset, t.password = password;
        t.enabled = !st.busy;
        const Reply r = ui.TextRow(t, value, rx0, y, rx1);
        y += r.h + 4;
        return r;
    };

    y += ui.Note(text.share_intro, x0, y, x1) + 10;
    // the server: a whole address pasted here fills the other fields
    if (field("ex.sf.server", text.share_server, text.share_server_hint, &f.server, 1000, Charset::Any, false).changed) {
        if (core::shares::SpreadAddress(f) && !f.port.empty()) st.advanced = true;
        st.error.clear();
    }
    if (field("ex.sf.share", text.share_share, text.share_share_hint, &f.share, 120, Charset::Any, false).changed) st.error.clear();
    field("ex.sf.folder", text.share_folder, text.share_optional, &f.folder, 1000, Charset::Any, false);

    RowSpec auth;
    auth.id = "ex.sf.auth", auth.icon = "lock", auth.label = text.share_auth, auth.enabled = !st.busy;
    if (!f.auth) auth.captions.push_back({text.share_guest});
    bool on = f.auth;
    Reply r = ui.ToggleRow(auth, &on, rx0, y, rx1);
    if (r.changed && !st.busy) f.auth = on, st.error.clear();
    y += r.h + 4;
    if (f.auth) {
        field("ex.sf.user", text.share_user, "", &f.user, 128, Charset::Any, false);
        field("ex.sf.password", text.share_password, st.password_kept ? text.share_password_kept : "", &f.password, 256, Charset::Any, true);
        field("ex.sf.domain", text.share_domain, text.share_optional, &f.domain, 128, Charset::Any, false);
    }

    RowSpec remember;
    remember.id = "ex.sf.remember", remember.icon = "star", remember.label = text.share_remember, remember.enabled = !st.busy;
    if (f.remember && f.auth) remember.captions.push_back({passwords_last ? text.share_remember_lasting : text.share_remember_session});
    on = f.remember;
    r = ui.ToggleRow(remember, &on, rx0, y, rx1);
    if (r.changed && !st.busy) f.remember = on;
    y += r.h + 4;

    if (port_settable) {
        RowSpec adv;
        adv.id = "ex.sf.advanced", adv.icon = "settings", adv.label = text.share_advanced, adv.kind = RowKind::Chevron;
        adv.value = st.advanced ? "" : f.port;
        r = ui.ActionRow(adv, rx0, y, rx1);
        if (r.activated) st.advanced = !st.advanced;
        y += r.h + 4;
        if (st.advanced) field("ex.sf.port", text.share_port, "445", &f.port, 5, Charset::Digits, false);
    }

    if (!st.error.empty()) y += 12 + ui.Note(st.error, x0, y + 12, x1, p.bad);
    if (st.busy) {
        ui.Spinner(x0 + 22, y + 40, 40);
        ui.TextFit(Weight::Regular, ui.theme.type.body, x0 + 60, y + 40 - ui.theme.type.body * kLine / 2, p.text_muted,
                   Fill(text.share_connecting, f.server), x1 - x0 - 60);
        y += 80;
    }

    // Forget (one being edited) at the left; Cancel and Connect at the right
    y += 24;
    ButtonSpec go;
    go.id = "ex.sf.connect", go.icon = "plug", go.label = text.share_connect, go.kind = ButtonKind::Primary, go.enabled = !st.busy;
    ButtonSpec cancel;
    cancel.id = "ex.sf.cancel", cancel.label = text.share_cancel;
    const float gx = x1 - ui.ButtonWidth(go), cx = gx - 20 - ui.ButtonWidth(cancel);
    if (!st.editing.empty()) {
        ButtonSpec forget;
        forget.id = "ex.sf.forget", forget.icon = "trash", forget.label = text.share_forget, forget.kind = ButtonKind::Danger, forget.enabled = !st.busy;
        if (ui.Button(forget, x0, y).activated && !st.busy) out.forget = true;
    }
    if (ui.Button(cancel, cx, y).activated) out.close = true;
    if (ui.Button(go, gx, y).activated && !st.busy) out.connect = true;
    y += go.height;
    ui.EndScroll(y + off - top);
    ui.EndGroup();
    ui.EndDrawer();
    st.height = y + off - top;
    return out;
}

} // namespace infinity::ui
