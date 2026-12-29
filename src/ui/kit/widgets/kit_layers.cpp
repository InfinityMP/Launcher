// The UI kit's own layers (kit.h), drawn by EndFrame over the page: the modal stack, the on-screen keyboard (the
// number pad when only digits are asked for) and the toasts.
// Ported from MKWMP (github.com/anarqz/mkwmp, native/probe/src/ingame/page.cpp: ShowModal, DrawModal, the Kb*
// functions, DrawKeyboard; toasts_exact.cpp: ToastCard, DrawToastsExact; commit 77bbef6; after the launcher's
// Controls/ModalHost.xaml, OnScreenKeyboard.xaml and ToastHost.xaml), released under MIT in this repo by its author.
#include "kit.h"

#include <algorithm>
#include <cctype>
#include <cmath>

namespace kit {

namespace {

uint32_t ModalUid(const std::string &id) { return Fnv1a(("\x01modal:" + id).c_str()); }
uint32_t KeyboardUid() { return Fnv1a("\x01keyboard:"); }

size_t Utf8Length(const std::string &s) {
    size_t n = 0;
    for (const char c : s)
        if ((static_cast<unsigned char>(c) & 0xC0) != 0x80) ++n;
    return n;
}

struct KbKeyDef {
    enum Kind : uint8_t { Char, Shift, Backspace, Space, Accept } kind;
    const char *lower, *upper;
    int span;
};

// The keyboard's five rows, ten columns wide.
const std::vector<std::vector<KbKeyDef>> &KbRows() {
    static const std::vector<std::vector<KbKeyDef>> rows = [] {
        std::vector<std::vector<KbKeyDef>> r(5);
        static const char *const digits[] = {"1", "2", "3", "4", "5", "6", "7", "8", "9", "0"};
        static const char *const shifted[] = {"!", "?", "'", "\"", "(", ")", "&", "+", "=", "%"};
        for (int i = 0; i < 10; ++i) r[0].push_back({KbKeyDef::Char, digits[i], shifted[i], 1});
        static const char *const q[] = {"q", "w", "e", "r", "t", "y", "u", "i", "o", "p"}, *const Q[] = {"Q", "W", "E", "R", "T", "Y", "U", "I", "O", "P"};
        for (int i = 0; i < 10; ++i) r[1].push_back({KbKeyDef::Char, q[i], Q[i], 1});
        static const char *const a[] = {"a", "s", "d", "f", "g", "h", "j", "k", "l"}, *const A[] = {"A", "S", "D", "F", "G", "H", "J", "K", "L"};
        for (int i = 0; i < 9; ++i) r[2].push_back({KbKeyDef::Char, a[i], A[i], 1});
        r[2].push_back({KbKeyDef::Char, "-", "-", 1});
        r[3].push_back({KbKeyDef::Shift, "", "", 1});
        static const char *const z[] = {"z", "x", "c", "v", "b", "n", "m"}, *const Z[] = {"Z", "X", "C", "V", "B", "N", "M"};
        for (int i = 0; i < 7; ++i) r[3].push_back({KbKeyDef::Char, z[i], Z[i], 1});
        r[3].push_back({KbKeyDef::Char, "_", "_", 1});
        r[3].push_back({KbKeyDef::Backspace, "", "", 1});
        r[4] = {{KbKeyDef::Char, ".", ",", 1}, {KbKeyDef::Char, "/", "\\", 1}, {KbKeyDef::Char, ":", ";", 1}, {KbKeyDef::Char, "@", "#", 1},
                {KbKeyDef::Space, "", "", 4}, {KbKeyDef::Accept, "", "", 2}};
        return r;
    }();
    return rows;
}

// The number pad's four rows, three columns wide: what a request for digits alone gets (Charset::Digits).
const std::vector<std::vector<KbKeyDef>> &KeypadRows() {
    static const std::vector<std::vector<KbKeyDef>> rows = {
        {{KbKeyDef::Char, "1", "1", 1}, {KbKeyDef::Char, "2", "2", 1}, {KbKeyDef::Char, "3", "3", 1}},
        {{KbKeyDef::Char, "4", "4", 1}, {KbKeyDef::Char, "5", "5", 1}, {KbKeyDef::Char, "6", "6", 1}},
        {{KbKeyDef::Char, "7", "7", 1}, {KbKeyDef::Char, "8", "8", 1}, {KbKeyDef::Char, "9", "9", 1}},
        {{KbKeyDef::Backspace, "", "", 1}, {KbKeyDef::Char, "0", "0", 1}, {KbKeyDef::Accept, "", "", 1}},
    };
    return rows;
}

} // namespace

// ================================================================ the modal stack
void Ui::OpenModal(const ModalSpec &spec) {
    for (Modal &m : modals_)
        if (m.spec.id == spec.id) { // the same one again: its content changes, it does not scale up again
            m.spec = spec;
            return;
        }
    Modal m;
    m.spec = spec;
    m.opened_at = now_ ? now_ : 1;
    modals_.push_back(std::move(m));
    modal_results_.erase(std::remove_if(modal_results_.begin(), modal_results_.end(), [&](const auto &r) { return r.first == spec.id; }), modal_results_.end());
    scroll_.erase("modal:" + spec.id + ".body");
    scroll_.erase("modal:" + spec.id + ".choices");
    if (!drawing_) { // it takes the input from now on (while drawing, EndFrame draws it and lists it)
        Layer l;
        l.id = spec.id;
        l.uid = ModalUid(spec.id);
        l.kind = 1;
        stack_.push_back(l);
    }
    animating_ = true;
}

void Ui::CloseModal(const std::string &id) {
    const auto it = std::find_if(modals_.begin(), modals_.end(), [&](const Modal &m) { return m.spec.id == id; });
    if (it == modals_.end()) return;
    modals_.erase(it);
    DropLayer(ModalUid(id));
}

bool Ui::ModalOpen(const std::string &id) const {
    return std::any_of(modals_.begin(), modals_.end(), [&](const Modal &m) { return m.spec.id == id; });
}

void Ui::FinishModal(const std::string &id, ModalResult::State state, int index) {
    if (!ModalOpen(id)) return;
    ModalResult r;
    r.state = state;
    r.index = index;
    if (modal_results_.size() >= 16) modal_results_.erase(modal_results_.begin()); // answers nobody asked for
    modal_results_.emplace_back(id, r);
    CloseModal(id);
}

ModalResult Ui::PollModal(const std::string &id) {
    for (size_t i = 0; i < modal_results_.size(); ++i) {
        if (modal_results_[i].first != id) continue;
        const ModalResult r = modal_results_[i].second;
        modal_results_.erase(modal_results_.begin() + static_cast<std::ptrdiff_t>(i));
        return r;
    }
    ModalResult r;
    r.state = ModalOpen(id) ? ModalResult::Open : ModalResult::None;
    return r;
}

void Ui::DrawModals() {
    size_t i = 0;
    while (i < modals_.size()) {
        const Modal m = modals_[i]; // a copy: a button of it may close it while it is drawn
        DrawModal(m);
        if (i < modals_.size() && modals_[i].spec.id == m.spec.id) ++i;
    }
}

// The card: 1080 wide over the dimmed page, the backdrop fading in 140 ms, the card in 160 ms scaling from 0.96 in
// 200 ms. It stays on the screen, clear of the hint bar; taller, its option list and its body give way and scroll.
void Ui::DrawModal(const Modal &modal) {
    const Palette &p = theme.pal;
    const Motion &mo = theme.motion;
    const ModalSpec &m = modal.spec;
    const std::string pre = "modal:" + m.id;
    const float backdrop = Progress(now_, modal.opened_at, mo.modal_backdrop);
    const float card_a = Progress(now_, modal.opened_at, mo.modal_fade);
    const float scale = 0.96f + 0.04f * EaseOutCubic(Progress(now_, modal.opened_at, mo.modal_scale));
    if (scale < 1 || card_a < 1) animating_ = true;
    PushLayer(m.id, Rect{0, 0, 0, 0}, m.dismissable, 1);
    RectFill(0, 0, W(), H(), p.dim, 0, backdrop);
    const float w = theme.m.modal_width, x0 = (W() - w) / 2, x1 = x0 + w, inner = w - 224;
    const float row = theme.m.row;
    const auto title = Lines(Weight::Regular, 34, m.title, inner - (m.busy ? 60 : 0));
    // the body: its text, then its paragraphs (each in its own tone), 27 with a line height of 40
    struct BodyLine {
        std::string text;
        ModalPara::Tone tone;
    };
    std::vector<BodyLine> body;
    for (auto &line : Lines(Weight::Regular, 27, m.body, inner - 20)) body.push_back({std::move(line), ModalPara::Muted});
    for (const ModalPara &para : m.paras) {
        const Weight wt = para.tone == ModalPara::Warning ? Weight::SemiBold : Weight::Regular;
        for (auto &line : Lines(wt, 27, para.text, inner - 20)) body.push_back({std::move(line), para.tone});
    }
    const float body_full = static_cast<float>(body.size()) * 40;
    float body_view = std::min(480.0f, body_full); // past it, or past the screen, the body scrolls
    float choices_h = 0;
    for (const ModalChoice &c : m.choices)
        choices_h += row + (c.caption.empty() ? 0.0f : 14 + 36 * static_cast<float>(Lines(Weight::Regular, 25, c.caption, inner - 76).size()) + 20);
    float choices_view = m.choices.empty() ? 0.0f : std::min(452.0f, choices_h + 8);
    std::vector<std::vector<std::string>> captions;
    float actions_h = m.actions.empty() ? 0.0f : 40;
    for (const ModalAction &a : m.actions) {
        captions.push_back(Lines(Weight::Regular, 25, a.caption, inner));
        actions_h += 88 + 16 + (captions.back().empty() ? 0.0f : 36 * static_cast<float>(captions.back().size()) + 8);
    }
    const float bottom_h = m.bottom.empty() ? 0.0f : 112.0f;
    const auto height = [&] {
        float h = 88 + static_cast<float>(title.size()) * 34 * kLine;
        if (!body.empty()) h += 12 + body_view;
        if (!m.choices.empty()) h += 24 + choices_view;
        return h + actions_h + 56;
    };
    const float room = H() - theme.m.hint_bar - 16 - 40;
    const auto shrink = [&](float &view, float keep) {
        const float over = height() + bottom_h - room;
        if (over > 0 && view > keep) view = std::max(keep, view - over);
    };
    shrink(choices_view, std::min(choices_view, 2 * row + 8));
    shrink(body_view, std::min(body_view, 2 * 40.0f));
    shrink(choices_view, std::min(choices_view, row + 8));
    shrink(body_view, std::min(body_view, 40.0f));
    const float h = height(), total = h + bottom_h;
    float y0 = (H() - total) / 2; // centred, moved up off the hint bar
    if (y0 + total > H() - theme.m.hint_bar - 16) y0 = std::max(std::min(40.0f, (H() - total) / 2), H() - theme.m.hint_bar - 16 - total);
    SetLayerBody(Rect{x0, y0, x1, y0 + total});

    // where the focus starts: the selected option, else the Bottom button, else the first action
    int default_choice = -1;
    for (size_t i = 0; i < m.choices.size(); ++i)
        if (m.choices[i].selected) default_choice = static_cast<int>(i);
    const bool default_action = default_choice < 0 && m.bottom.empty();

    const int v0 = Mark();
    const float page_alpha = SetAlpha(Alpha() * card_a);
    RectFill(x0, y0, x1, y0 + total, p.modal, 0); // overlays are square
    float y = y0 + 88;
    if (m.busy) Spinner(x1 - 112 - 22, y + 34 * kLine / 2, 44);
    for (const auto &line : title) {
        Text(Weight::Regular, 34, x0 + 112, y, p.text, line);
        y += 34 * kLine;
    }
    if (!body.empty()) {
        y += 12;
        ScrollSpec spec;
        spec.edge = 48;
        const float off = BeginScroll(pre + ".body", Rect{x0 + 112, y, x1 - 112, y + body_view}, spec);
        float ly = y - off;
        for (const BodyLine &line : body) {
            if (ly + 40 > y && ly < y + body_view) {
                const bool warn = line.tone == ModalPara::Warning;
                Text(warn ? Weight::SemiBold : Weight::Regular, 27, x0 + 112, ly, warn ? p.warn : line.tone == ModalPara::Plain ? p.text : p.text_muted, line.text);
            }
            ly += 40;
        }
        EndScroll(body_full);
        y += body_view;
    }
    int action = -1, choice = -1;
    bool bottom = false;
    if (!m.choices.empty()) {
        y += 24;
        ScrollSpec spec;
        spec.edge = 48;
        const float off = BeginScroll(pre + ".choices", Rect{x0 + 112, y, x1 - 112, y + choices_view}, spec);
        float cy = y + 4 - off;
        for (size_t i = 0; i < m.choices.size(); ++i) {
            RowSpec rs;
            rs.id = pre + ".choice:" + std::to_string(i);
            rs.label = m.choices[i].label;
            rs.check = m.choices[i].selected;
            rs.art = m.choices[i].art;
            rs.mark = m.choices[i].mark;
            rs.is_default = static_cast<int>(i) == default_choice;
            if (!m.choices[i].caption.empty()) rs.captions.push_back({m.choices[i].caption, 0});
            const Reply reply = Row(rs, x0 + 112 + 14, cy, x1 - 112 - 22);
            if (reply.activated) choice = static_cast<int>(i);
            cy += reply.h;
        }
        EndScroll(cy + off - y + 4);
        y += choices_view;
    }
    if (!m.actions.empty()) {
        y += 40;
        for (size_t i = 0; i < m.actions.size(); ++i) {
            ButtonSpec b;
            b.id = pre + ".action:" + std::to_string(i);
            b.label = m.actions[i].label;
            b.kind = m.actions[i].kind;
            b.enabled = m.actions[i].enabled;
            b.width = 630;
            b.is_default = default_action && i == 0;
            if (Button(b, (W() - 630) / 2, y + 8).activated) action = static_cast<int>(i);
            y += 88 + 16;
            if (!captions[i].empty()) {
                for (const std::string &line : captions[i]) {
                    Text(Weight::Regular, 25, (W() - TextWidth(Weight::Regular, 25, line)) / 2, y, p.text_muted, line);
                    y += 36;
                }
                y += 8;
            }
        }
    }
    if (!m.bottom.empty()) {
        ButtonSpec b;
        b.id = pre + ".bottom";
        b.kind = ButtonKind::Bottom;
        b.label = m.bottom;
        b.width = w;
        b.height = 112;
        b.em = 34;
        b.weight = Weight::Regular;
        b.is_default = default_choice < 0;
        bottom = Button(b, x0, y0 + h).activated;
    }
    SetAlpha(page_alpha);
    ScaleAbout(v0, W() / 2, y0 + total / 2, scale);
    PopLayer();
    if (choice >= 0) FinishModal(m.id, ModalResult::Choice, choice);
    else if (action >= 0) FinishModal(m.id, ModalResult::Action, action);
    else if (bottom) FinishModal(m.id, ModalResult::Dismissed, -1);
}

// ================================================================ the on-screen keyboard
void Ui::OpenKeyboard(const KeyboardSpec &k) {
    kb_.spec = k;
    kb_.text = k.text;
    kb_.cursor = kb_.text.size();
    kb_.select = kb_.cursor;
    kb_.shift = 0;
    kb_.in_place = hands_ == Hands::Keyboard || hands_ == Hands::Mouse; // a controller or a finger: the sheet
    kb_.dragging = false;
    kb_.slide = 0;
    kb_.undo.clear(), kb_.redo.clear();
    kb_.edit = 0;
    kb_.typed_at = now_;
    kb_.open = true;
    kb_.at = now_ ? now_ : 1;
    kb_result_ = KeyboardResult();
    kb_result_owner_.clear();
    if (!drawing_) {
        Layer l;
        l.uid = KeyboardUid();
        l.kind = 2;
        stack_.push_back(l);
    }
    animating_ = true;
}

// Cancel: B, Esc, a tap beside the sheet.
void Ui::CloseKeyboard() {
    if (!kb_.open) return;
    kb_.open = false;
    kb_.at = now_ ? now_ : 1;
    if (kb_result_.state != KeyboardResult::Accepted) {
        kb_result_.state = KeyboardResult::Cancelled;
        kb_result_.text.clear();
        kb_result_owner_ = kb_.spec.owner;
    }
    DropLayer(KeyboardUid());
}

KeyboardResult Ui::PollKeyboard(const std::string &owner, const Rect *anchor) {
    KeyboardResult r;
    if (kb_.open && kb_.spec.owner == owner) {
        if (anchor) kb_.spec.anchor = *anchor;
        r.state = KeyboardResult::Open;
        r.text = kb_.text;
    } else if (kb_result_.state != KeyboardResult::None && kb_result_owner_ == owner) {
        r = kb_result_;
        kb_result_ = KeyboardResult();
        kb_result_owner_.clear();
    }
    return r;
}

bool Ui::KbAllowed(const std::string &c) const {
    if (c.empty()) return false;
    if (kb_.spec.charset == Charset::Any) return true;
    if (c.size() != 1) return false;
    const char ch = c[0];
    const bool digit = ch >= '0' && ch <= '9', letter = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
    if (kb_.spec.charset == Charset::Digits) return digit;
    if (kb_.spec.charset == Charset::Code) return digit || letter;
    return digit || letter || ch == '_' || ch == '-';
}

bool Ui::KbCanAccept() const { return static_cast<int>(Utf8Length(kb_.text)) >= kb_.spec.min_length; }

void Ui::KbType(const std::string &typed) {
    std::string c = typed;
    if (kb_.spec.charset == Charset::Code && c.size() == 1 && c[0] >= 'a' && c[0] <= 'z') c[0] = static_cast<char>(c[0] - 'a' + 'A'); // codes are upper case
    if ((kb_.spec.max_length > 0 && static_cast<int>(Utf8Length(kb_.text)) >= kb_.spec.max_length) || !KbAllowed(c)) return;
    kb_.cursor = std::min(kb_.cursor, kb_.text.size());
    kb_.text.insert(kb_.cursor, c);
    kb_.cursor += c.size();
    kb_.select = kb_.cursor;
    if (kb_.shift == 1) kb_.shift = 0;
}

namespace {
// The start of the character before at, and of the one after it (whole UTF-8 characters).
size_t CharBefore(const std::string &t, size_t at) {
    if (at == 0) return 0;
    size_t n = std::min(at, t.size()) - 1;
    while (n > 0 && (static_cast<unsigned char>(t[n]) & 0xC0) == 0x80) --n;
    return n;
}
size_t CharAfter(const std::string &t, size_t at) {
    if (at >= t.size()) return t.size();
    size_t n = at + 1;
    while (n < t.size() && (static_cast<unsigned char>(t[n]) & 0xC0) == 0x80) ++n;
    return n;
}
} // namespace

// The character before the cursor.
void Ui::KbBackspace() {
    std::string &t = kb_.text;
    kb_.cursor = std::min(kb_.cursor, t.size());
    if (KbEraseSelection()) return;
    if (kb_.cursor == 0) return;
    const size_t from = CharBefore(t, kb_.cursor);
    t.erase(from, kb_.cursor - from);
    kb_.cursor = kb_.select = from;
}

void Ui::KbDelete() {
    std::string &t = kb_.text;
    if (KbEraseSelection()) return;
    kb_.cursor = kb_.select = std::min(kb_.cursor, t.size());
    t.erase(kb_.cursor, CharAfter(t, kb_.cursor) - kb_.cursor);
}

void Ui::KbMove(int by) {
    kb_.cursor = std::min(kb_.cursor, kb_.text.size());
    for (; by < 0; ++by) kb_.cursor = CharBefore(kb_.text, kb_.cursor);
    for (; by > 0; --by) kb_.cursor = CharAfter(kb_.text, kb_.cursor);
    kb_.select = kb_.cursor;
}

void Ui::KbMoveTo(bool end) { kb_.cursor = kb_.select = end ? kb_.text.size() : 0; }

void Ui::KbShift() {
    if (kb_.spec.charset != Charset::Digits && kb_.spec.charset != Charset::Code) kb_.shift = (kb_.shift + 1) % 3;
}

void Ui::KbAccept() {
    if (!kb_.open || !KbCanAccept()) return;
    kb_result_.state = KeyboardResult::Accepted;
    kb_result_.text = kb_.text;
    kb_result_owner_ = kb_.spec.owner;
    CloseKeyboard();
}

// A physical keyboard types into the field while the sheet is up, each character as if its key were pressed (so the
// field's rules and limit hold).
void Ui::KbKey(const KeyPress &key) {
    if (kb_.in_place) {
        KbKeyInPlace(key);
        return;
    }
    const uint32_t code = key.hid;
    const bool shift = key.shift;
    if (code >= 4 && code <= 29) KbType(std::string(1, static_cast<char>((shift ? 'A' : 'a') + static_cast<int>(code - 4))));
    else if (code >= 30 && code <= 39 && !shift) KbType(std::string(1, code == 39 ? '0' : static_cast<char>('1' + static_cast<int>(code - 30))));
    else if (code >= 89 && code <= 98) KbType(std::string(1, code == 98 ? '0' : static_cast<char>('1' + static_cast<int>(code - 89))));
    else if (code == 45) KbType(shift ? "_" : "-");
    else if (code == 44) KbType(" ");
    else if (code == 42) KbBackspace();
    else if (code == 76) KbDelete();
    else if (code == 79) KbMove(1);
    else if (code == 80) KbMove(-1);
    else if (code == 74) KbMoveTo(false);
    else if (code == 77) KbMoveTo(true);
    else if (code == 40 || code == 88) KbAccept();
    else if (code == 41) CloseKeyboard();
}

// The sheet at the bottom of the stage (its top corners 30), sliding in 240 ms and out in 180 ms over the dimmed page:
// the title line with the rule and the count, the text in its box with the caret, five rows of keys, its own hint bar.
// For digits alone it is the number pad: four rows of three wide keys and the field as wide as they are, in a card in
// the middle of the stage (radius 30, coming in as a modal does) with its hints in its own footer.
void Ui::DrawKeyboard() {
    if (!kb_.at) return;
    if (kb_.in_place) {
        DrawKeyboardInPlace();
        return;
    }
    const Palette &p = theme.pal;
    const Motion &mo = theme.motion;
    const bool keypad = kb_.spec.charset == Charset::Digits;
    const auto &rows = keypad ? KeypadRows() : KbRows();
    const float col = keypad ? 232.0f : 132.0f; // a key one column wide
    const float keys_h = static_cast<float>(rows.size()) * 90;
    const float sheet = 28 + 24 * kLine + 8 + 88 + 16 + keys_h + 10 + theme.m.hint_bar;
    // the number pad's card: 48 around its content, its hints in a footer 96 high under a rule
    const float card_pad = 48, card_foot = 96;
    const float card_h = 40 + 24 * kLine + 8 + 88 + 16 + keys_h + 16 + card_foot;
    const float tm = now_ > kb_.at ? static_cast<float>(now_ - kb_.at) : 0.0f;
    if (!kb_.open && tm >= mo.panel_out) {
        kb_.at = 0;
        return;
    }
    const bool open = kb_.open;
    const KeyboardSpec &k = kb_.spec;
    const float cw = keypad ? 3 * (col + 8) - 8 : 1392.0f, cx0 = (W() - cw) / 2, cx1 = cx0 + cw;
    float shift = 0, card_a = 1, scale = 1;
    float top, x0 = 0, x1 = W(), bottom = H();
    if (keypad) { // a modal card in the middle, fading and growing in as a modal does, fading out
        card_a = open ? Progress(now_, kb_.at, mo.modal_fade) : 1 - Clamp01(tm / mo.panel_out);
        scale = open ? 0.96f + 0.04f * EaseOutCubic(Progress(now_, kb_.at, mo.modal_scale)) : 1;
        if (card_a < 1 || scale < 1) animating_ = true;
        x0 = cx0 - card_pad, x1 = cx1 + card_pad;
        top = std::round((H() - card_h) / 2), bottom = top + card_h;
    } else { // the sheet at the bottom
        shift = open ? sheet * (1 - EaseOutCubic(tm / mo.panel_in)) : sheet * EaseInCubic(tm / mo.panel_out);
        if (shift > 0) animating_ = true;
        top = H() - sheet;
    }
    if (open) {
        PushLayer("", Rect{x0, top, x1, bottom}, true, 2);
        RectFill(0, 0, W(), H(), p.dim, 0, Clamp01(tm / mo.modal_backdrop));
    } else if (keypad) {
        RectFill(0, 0, W(), H(), p.dim, 0, card_a);
    }
    const int vtx = Mark();
    const float page_alpha = SetAlpha(Alpha() * card_a);
    if (keypad) RectFill(x0, top, x1, bottom, p.background, 0); // overlays are square
    else RectFill(0, top, W(), H(), p.background, 0);
    float y = top + (keypad ? 40 : 28);
    // what is typed: its title (24 SemiBold), the rule in the middle, the count at the right (in the warning colour when full)
    const int count = static_cast<int>(Utf8Length(kb_.text));
    const bool full = k.max_length > 0 && count >= k.max_length;
    const std::string counter = k.max_length > 0 ? std::to_string(count) + "/" + std::to_string(k.max_length) : std::string();
    const float ctw = TextWidth(Weight::SemiBold, 24, counter);
    Text(Weight::SemiBold, 24, cx1 - 6 - ctw, y, full ? p.warn : p.text_muted, counter);
    if (k.title.empty()) {
        TextFit(Weight::Regular, 24, cx0 + 6, y, p.text_muted, k.rule, cx1 - cx0 - 12 - ctw - 12);
    } else {
        // alone on its line the title has all of it; with a rule, its half
        TextFit(Weight::SemiBold, 24, cx0 + 6, y, p.text_muted, k.title, k.rule.empty() ? cw - 12 - ctw - 12 : cw / 2 - 6);
        Text(Weight::Regular, 24, (cx0 + cx1 - TextWidth(Weight::Regular, 24, k.rule)) / 2, y, p.text_muted, k.rule);
    }
    y += 24 * kLine + 8;
    // the text: 38 in a box 88 high (the surface, the accent 2.5, radius 12), the caret (3 x 46) after it
    RectFill(cx0, y, cx1, y + 88, p.surface, theme.m.radius_control);
    RectLine(cx0, y, cx1, y + 88, p.accent, theme.m.radius_control, theme.m.outline);
    std::string shown = kb_.text;
    if (k.password) { // a dot for each character
        shown.clear();
        for (int i = 0; i < count; ++i) shown += "\xE2\x80\xA2";
    }
    // the caret at the cursor; a text wider than the box slides left so the caret stays in it
    const size_t at = std::min(kb_.cursor, kb_.text.size());
    const size_t shown_at = k.password ? 3 * Utf8Length(kb_.text.substr(0, at)) : at; // a dot is 3 bytes
    const float room = cw - 52 - 7, full_w = TextWidth(Weight::Regular, 38, shown);
    const float caret_w = TextWidth(Weight::Regular, 38, shown.substr(0, shown_at));
    const float slide = full_w <= room ? 0 : std::clamp(caret_w - room * 0.8f, 0.0f, full_w - room);
    dl_->PushClipRect(P(cx0 + 20, y), P(cx1 - 20, y + 88), true);
    Text(Weight::Regular, 38, cx0 + 26 - slide, y + 44 - 38 * kLine / 2, p.text, shown);
    dl_->PopClipRect();
    const float caret_x = cx0 + 26 + caret_w - slide + (at == kb_.text.size() ? 4.0f : 0.0f);
    RectFill(caret_x, y + 44 - 23, caret_x + 3, y + 44 + 23, p.accent, 1.5f);
    y += 88 + 16;
    // the keys: ten columns (132 a column, 8 between; each key with a margin of 4), centred; the number pad's three
    // columns are 232 each
    const bool plain = k.charset == Charset::Digits || k.charset == Charset::Code; // no Shift
    const bool key_caps = hands_ == Hands::Keyboard || hands_ == Hands::Mouse;
    enum { kNone, kType, kSpace, kBack, kShiftKey, kOk } did = kNone;
    std::string typed;
    for (size_t ri = 0; ri < rows.size(); ++ri) {
        float row_w = 0;
        for (const KbKeyDef &key : rows[ri]) row_w += static_cast<float>(key.span) * col + static_cast<float>(key.span - 1) * 8 + 8;
        float x = (W() - row_w) / 2;
        for (size_t ci = 0; ci < rows[ri].size(); ++ci) {
            const KbKeyDef &key = rows[ri][ci];
            const float w = static_cast<float>(key.span) * col + static_cast<float>(key.span - 1) * 8;
            const float kx = x + 4, ky = y + 4;
            x += w + 8;
            // a code's keys: its letters in capitals, its digits as they are (not Shift's symbols)
            const bool letter = key.lower[0] >= 'a' && key.lower[0] <= 'z';
            const std::string label = key.kind != KbKeyDef::Char ? std::string()
                                      : k.charset == Charset::Code ? std::string(letter ? key.upper : key.lower)
                                      : std::string(kb_.shift > 0 ? key.upper : key.lower);
            const bool enabled = key.kind == KbKeyDef::Char ? KbAllowed(label) : key.kind == KbKeyDef::Space ? KbAllowed(" ")
                                 : key.kind == KbKeyDef::Shift ? !plain : key.kind == KbKeyDef::Accept ? KbCanAccept() : true;
            const bool lit = key.kind == KbKeyDef::Shift && kb_.shift > 0 && !plain;
            const float a = enabled ? 1 : 0.3f;
            const std::string id = "kb:" + std::to_string(ri) + ":" + std::to_string(ci);
            RectFill(kx, ky, kx + w, ky + 82, key.kind == KbKeyDef::Accept ? p.accent : lit ? p.accent_soft : p.surface, theme.m.radius_control, a);
            if (open && enabled) HoverFill(id, kx, ky, kx + w, ky + 82, theme.m.radius_control);
            // OK keeps its accent under the focus (its label stays readable in either theme)
            if (open && enabled && Focused(id)) FocusRing(kx, ky, kx + w, ky + 82, theme.m.radius_control, key.kind == KbKeyDef::Accept ? p.accent : p.focus_fill, theme.m.ring);
            const float cy = ky + 41;
            int shortcut = -1;
            switch (key.kind) {
            case KbKeyDef::Char:
                Text(Weight::SemiBold, 36, kx + (w - TextWidth(Weight::SemiBold, 36, label)) / 2, cy - 36 * kLine / 2 - 1.5f, p.text, label, a);
                break;
            case KbKeyDef::Space:
                Text(Weight::SemiBold, 26, kx + (w - TextWidth(Weight::SemiBold, 26, strings.space)) / 2, cy - 26 * kLine / 2 - 1.5f, p.text_muted, strings.space, a);
                shortcut = static_cast<int>(Pad::Y);
                break;
            case KbKeyDef::Accept:
                Text(Weight::SemiBold, 36, kx + (w - TextWidth(Weight::SemiBold, 36, strings.ok)) / 2, cy - 36 * kLine / 2 - 1.5f, p.on_accent, strings.ok, a);
                shortcut = static_cast<int>(Pad::Start);
                break;
            case KbKeyDef::Shift:
                Icon("shift", kx + (w - 42) / 2, cy - 21, 42, lit ? p.accent : p.text, 2, a);
                shortcut = static_cast<int>(Pad::L3);
                break;
            case KbKeyDef::Backspace:
                Icon("backspace", kx + (w - 42) / 2, cy - 21, 42, p.text, 2, a);
                shortcut = static_cast<int>(Pad::X);
                break;
            }
            if (shortcut >= 0 && !key_caps) { // the controller's button that does the same from anywhere, small at the top right
                const float gs = 24.0f / 42, gw = HintGlyphWidth(static_cast<Pad>(shortcut), gs);
                const float keep = SetAlpha(Alpha() * 0.75f * a);
                HintGlyph(static_cast<Pad>(shortcut), kx + w - 8 - gw, ky + 7 + 12, gs);
                SetAlpha(keep);
            }
            if (!open || !enabled) continue;
            const bool first = ri == (keypad ? 0u : 1u) && ci == 0; // the focus starts on q, or on the number pad's 1
            if (!Stop(id, Rect{kx, ky, kx + w, ky + 82}, first ? kStopDefault : 0u).activated) continue;
            switch (key.kind) {
            case KbKeyDef::Char: did = kType, typed = label; break;
            case KbKeyDef::Space: did = kSpace; break;
            case KbKeyDef::Backspace: did = kBack; break;
            case KbKeyDef::Shift: did = kShiftKey; break;
            default: did = kOk; break;
            }
        }
        y += 90;
    }
    // its hint bar: a physical keyboard types here, so only Cancel and OK; else the controller's shortcuts
    std::vector<Hint> hints;
    if (key_caps) {
        hints = {{Pad::Back, strings.cancel}, {Pad::Accept, strings.ok}};
    } else {
        hints.push_back({Pad::LB, ""});
        hints.push_back({Pad::RB, strings.cursor});
        if (!plain) hints.push_back({Pad::L3, strings.shift});
        hints.push_back({Pad::X, strings.backspace});
        hints.push_back({Pad::Back, strings.cancel});
        hints.push_back({Pad::Start, strings.ok});
    }
    if (keypad) { // in its footer, under a rule
        RectFill(x0 + card_pad / 2, bottom - card_foot, x1 - card_pad / 2, bottom - card_foot + theme.m.rule, p.rule);
        HintRow(hints, x1 - card_pad / 2, bottom - card_foot / 2);
    } else {
        HintBar(hints, H() - theme.m.hint_bar);
    }
    SetAlpha(page_alpha);
    if (keypad) ScaleAbout(vtx, W() / 2, (top + bottom) / 2, scale);
    else Shift(vtx, 0, shift);
    if (open) PopLayer();
    switch (did) {
    case kType: KbType(typed); break;
    case kSpace: KbType(" "); break;
    case kBack: KbBackspace(); break;
    case kShiftKey: KbShift(); break;
    case kOk: KbAccept(); break;
    default: break;
    }
}

// ================================================================ a field edited in place
// With the keyboard or the mouse in hand a field is edited where it is: the system's typed text (any language, its
// IME), a caret and a selection (Shift with the arrows, Home and End, Ctrl for words; the pointer pressed and dragged),
// Ctrl+A, C, X, V, Z and Y. Enter keeps it, Esc leaves it as it was, a click beside it keeps it.

bool Ui::KbEraseSelection() {
    if (kb_.select == kb_.cursor) return false;
    const size_t lo = std::min(kb_.select, kb_.cursor), hi = std::min(std::max(kb_.select, kb_.cursor), kb_.text.size());
    kb_.text.erase(lo, hi - lo);
    kb_.cursor = kb_.select = lo;
    return true;
}

std::string Ui::KbSelected() const {
    const size_t lo = std::min(kb_.select, kb_.cursor), hi = std::min(std::max(kb_.select, kb_.cursor), kb_.text.size());
    return lo < hi ? kb_.text.substr(lo, hi - lo) : std::string();
}

void Ui::KbRemember(int kind) {
    // a run of typing (or of erasing) within a second is one step back
    if (kind != 0 && kind == kb_.edit && now_ - kb_.edit_at < 1000) {
        kb_.edit_at = now_;
        return;
    }
    kb_.edit = kind, kb_.edit_at = now_;
    if (!kb_.undo.empty() && kb_.undo.back().first == kb_.text) return;
    kb_.undo.emplace_back(kb_.text, kb_.cursor);
    if (kb_.undo.size() > 100) kb_.undo.erase(kb_.undo.begin());
    kb_.redo.clear();
}

void Ui::KbText(const std::string &utf8) {
    bool first = true;
    for (size_t i = 0; i < utf8.size();) {
        const size_t next = CharAfter(utf8, i);
        std::string c = utf8.substr(i, next - i);
        i = next;
        if (c == "\n" || c == "\r" || c == "\t") c = " "; // one line
        if (static_cast<unsigned char>(c[0]) < 0x20) continue;
        if (first) {
            KbRemember(1);
            KbEraseSelection();
            first = false;
        }
        KbType(c);
    }
    kb_.typed_at = now_;
}

namespace {
bool WordChar(const std::string &t, size_t at) {
    const unsigned char c = static_cast<unsigned char>(t[at]);
    return c >= 0x80 || std::isalnum(c) || c == '_';
}
} // namespace

void Ui::KbWord(int dir, bool select) {
    const std::string &t = kb_.text;
    size_t at = std::min(kb_.cursor, t.size());
    if (dir < 0) { // back over the spaces, then over the word
        while (at > 0 && !WordChar(t, CharBefore(t, at))) at = CharBefore(t, at);
        while (at > 0 && WordChar(t, CharBefore(t, at))) at = CharBefore(t, at);
    } else { // over the word, then over the spaces
        while (at < t.size() && WordChar(t, at)) at = CharAfter(t, at);
        while (at < t.size() && !WordChar(t, at)) at = CharAfter(t, at);
    }
    kb_.cursor = at;
    if (!select) kb_.select = at;
}

void Ui::KbKeyInPlace(const KeyPress &key) {
    const uint32_t code = key.hid;
    std::string &t = kb_.text;
    kb_.cursor = std::min(kb_.cursor, t.size()), kb_.select = std::min(kb_.select, t.size());
    kb_.typed_at = now_;
    auto restore = [&](std::vector<std::pair<std::string, size_t>> &from, std::vector<std::pair<std::string, size_t>> &to) {
        if (from.empty()) return;
        to.emplace_back(t, kb_.cursor);
        t = from.back().first;
        kb_.cursor = kb_.select = std::min(from.back().second, t.size());
        from.pop_back();
        kb_.edit = 0;
    };
    if (key.ctrl) {
        switch (code) {
        case 4: kb_.select = 0, kb_.cursor = t.size(); break; // A
        case 6:                                                // C
            if (clipboard_ && !kb_.spec.password && kb_.select != kb_.cursor) clipboard_->Set(KbSelected());
            break;
        case 27: // X
            if (clipboard_ && !kb_.spec.password && kb_.select != kb_.cursor) {
                clipboard_->Set(KbSelected());
                KbRemember();
                KbEraseSelection();
            }
            break;
        case 25: // V
            if (clipboard_) {
                KbRemember();
                kb_.edit = 0;
                KbText(clipboard_->Get());
            }
            break;
        case 29: key.shift ? restore(kb_.redo, kb_.undo) : restore(kb_.undo, kb_.redo); break; // Z, Shift+Z
        case 28: restore(kb_.redo, kb_.undo); break;                                         // Y
        case 80: KbWord(-1, key.shift); break;
        case 79: KbWord(1, key.shift); break;
        case 42: // the word before
            KbRemember(2);
            if (kb_.select == kb_.cursor) KbWord(-1, true);
            KbEraseSelection();
            break;
        case 76: // the word after
            KbRemember(2);
            if (kb_.select == kb_.cursor) KbWord(1, true);
            KbEraseSelection();
            break;
        default: break;
        }
        return;
    }
    switch (code) {
    case 42: KbRemember(2), KbBackspace(); break;
    case 76: KbRemember(2), KbDelete(); break;
    case 80: // left: a selection collapses to its start
        if (kb_.select != kb_.cursor && !key.shift) kb_.cursor = std::min(kb_.cursor, kb_.select);
        else kb_.cursor = CharBefore(t, kb_.cursor);
        if (!key.shift) kb_.select = kb_.cursor;
        break;
    case 79:
        if (kb_.select != kb_.cursor && !key.shift) kb_.cursor = std::max(kb_.cursor, kb_.select);
        else kb_.cursor = CharAfter(t, kb_.cursor);
        if (!key.shift) kb_.select = kb_.cursor;
        break;
    case 74: case 82: // Home, Up
        kb_.cursor = 0;
        if (!key.shift) kb_.select = 0;
        break;
    case 77: case 81: // End, Down
        kb_.cursor = t.size();
        if (!key.shift) kb_.select = kb_.cursor;
        break;
    case 40: case 88:
        if (KbCanAccept()) KbAccept();
        break;
    case 41: CloseKeyboard(); break;
    default: break; // the characters come as text
    }
}

size_t Ui::KbIndexAt(float x) const {
    const std::string &t = kb_.text;
    const float local = x - (kb_.box.x0 + kb_.inset) + kb_.slide;
    size_t best = 0;
    float best_d = std::fabs(local);
    for (size_t at = 0; at < t.size();) {
        at = CharAfter(t, at);
        const std::string shown = kb_.spec.password ? std::string() : t.substr(0, at);
        float w = 0;
        if (kb_.spec.password) {
            std::string dots;
            for (size_t n = Utf8Length(t.substr(0, at)); n > 0; --n) dots += "\xE2\x80\xA2";
            w = TextWidth(Weight::Regular, kb_.em, dots);
        } else {
            w = TextWidth(Weight::Regular, kb_.em, shown);
        }
        if (std::fabs(local - w) < best_d) best_d = std::fabs(local - w), best = at;
    }
    return best;
}

// The field's box in the accent, the text with the selection under it and the caret (blinking, steady while typing).
// Without a box of its own (a link that asks for text) it is drawn in the middle of the dimmed page under its title.
void Ui::DrawKeyboardInPlace() {
    if (!kb_.open) {
        kb_.at = 0;
        return;
    }
    const Palette &p = theme.pal;
    const KeyboardSpec &k = kb_.spec;
    Rect b = k.anchor;
    const bool floating = b.W() <= 1 || b.H() <= 1;
    if (floating) {
        const float w = std::min(1100.0f, W() - 160);
        b = Rect{(W() - w) / 2, H() / 2 - 44, (W() + w) / 2, H() / 2 + 44};
    }
    PushLayer("", floating ? Rect{b.x0, b.y0 - 60, b.x1, b.y1} : b, true, 2);
    if (floating) {
        RectFill(0, 0, W(), H(), p.dim);
        const std::string &title = k.title.empty() ? k.rule : k.title;
        TextFit(Weight::SemiBold, 24, b.x0 + 6, b.y0 - 24 * kLine - 10, p.text, title, b.W() - 12);
    }
    const float em = k.anchor_em > 0 ? k.anchor_em : std::clamp(b.H() * 0.4f, 20.0f, 38.0f);
    const float inset = floating ? 26 : k.anchor_inset, cy = (b.y0 + b.y1) / 2;
    kb_.box = b, kb_.em = em, kb_.inset = inset;
    RectFill(b.x0, b.y0, b.x1, b.y1, p.surface, theme.m.radius_control);
    RectLine(b.x0, b.y0, b.x1, b.y1, p.accent, theme.m.radius_control, theme.m.outline);
    const std::string &t = kb_.text;
    auto shown_of = [&](size_t bytes) { // what is drawn for the text up to bytes
        if (!k.password) return t.substr(0, bytes);
        std::string dots;
        for (size_t n = Utf8Length(t.substr(0, bytes)); n > 0; --n) dots += "\xE2\x80\xA2";
        return dots;
    };
    const std::string shown = shown_of(t.size());
    const size_t cursor = std::min(kb_.cursor, t.size()), select = std::min(kb_.select, t.size());
    const float room = std::max(10.0f, b.W() - 2 * inset), full_w = TextWidth(Weight::Regular, em, shown);
    const float caret_w = TextWidth(Weight::Regular, em, shown_of(cursor));
    // the text moves only as far as the caret needs to stay in the box
    float slide = kb_.slide;
    if (caret_w - slide > room) slide = caret_w - room;
    if (caret_w - slide < 0) slide = caret_w;
    kb_.slide = slide = std::clamp(slide, 0.0f, std::max(0.0f, full_w - room + 4));
    const float tx = b.x0 + inset - slide;
    dl_->PushClipRect(P(b.x0 + inset - 4, b.y0), P(b.x1 - inset + 4, b.y1), true);
    if (select != cursor) {
        const float sx0 = TextWidth(Weight::Regular, em, shown_of(std::min(select, cursor)));
        const float sx1 = TextWidth(Weight::Regular, em, shown_of(std::max(select, cursor)));
        RectFill(tx + sx0, cy - em * 0.72f, tx + sx1, cy + em * 0.72f, p.accent_soft, 4);
    }
    Text(Weight::Regular, em, tx, cy - em * kLine / 2, p.text, shown);
    dl_->PopClipRect();
    const bool steady = now_ - kb_.typed_at < 600;
    if (steady || ((now_ - kb_.typed_at) / 530) % 2 == 1) {
        const float cx = tx + caret_w;
        RectFill(cx - 1, cy - em * 0.62f, cx + 2, cy + em * 0.62f, p.accent, 1.5f);
    }
    animating_ = true; // the caret blinks
    const Reply r = Stop("kb.inplace", b, kStopTap | kStopDefault);
    if (r.tapped) { // a press places the caret; dragging selects from there
        const size_t at = KbIndexAt(r.tap_x);
        if (!kb_.dragging) kb_.select = at;
        kb_.cursor = at;
        kb_.dragging = true;
        kb_.typed_at = now_;
    } else {
        kb_.dragging = false;
    }
    PopLayer();
    if (r.activated && KbCanAccept()) KbAccept(); // a controller's A
}

// ================================================================ toasts
// The stack at the top right, 640 wide: each card (the toast surface, radius 18, the rule as its outline; an error's in
// the bad colour) has a 68 disc tinted with its kind and the kind's icon, the title (28 Bold) and the body (24, lines
// 32 high, muted).
void Ui::DrawToasts() {
    toasts.Tick(now_, theme.motion);
    toast_boxes_.clear();
    if (toasts.Cards().empty() || !fonts_) return;
    animating_ = true;
    const Palette &p = theme.pal;
    const Metrics &m = theme.m;
    const float rule = m.rule, pad_x = 24, pad_y = 20, disc = 68, gap = 20;
    const float x0 = W() - m.toast_right - m.toast_width;
    const float full_w = m.toast_width - 2 * rule - 2 * pad_x - disc - gap;
    // a card that can be pressed names its button at the right (not for a finger: the card itself is the button)
    const float glyph_k = 30.0f / 42, glyph_w = toast_hints && hands_ != Hands::Touch ? HintGlyphWidth(Pad::Select, glyph_k) : 0;
    const float title_em = theme.type.toast_title, body_em = theme.type.toast_body;
    const float title_line = title_em * kLine, body_line = std::max(theme.type.toast_body_line, body_em * kLine);
    float y = m.toast_top;
    for (const ToastCard &c : toasts.Cards()) {
        const ToastSpec &t = c.toast;
        const ToastAnim anim = ToastStack::Anim(c, now_, theme.motion);
        const bool pressable = t.pressable && !t.id.empty() && !c.left;
        const float text_w = full_w - (pressable && glyph_w > 0 ? glyph_w + 16 : 0);
        const auto title = Lines(Weight::Bold, title_em, t.title, text_w);
        const auto body = Lines(Weight::Regular, body_em, t.body, text_w);
        const float text_h = static_cast<float>(title.size()) * title_line + (body.empty() ? 0 : 2 + static_cast<float>(body.size()) * body_line);
        const float content = std::max(disc, text_h), h = 2 * rule + 2 * pad_y + content;
        if (anim.alpha > 0) {
            const float keep = SetAlpha(Alpha() * anim.alpha);
            const float x = x0 + anim.shift;
            RectFill(x + rule / 2, y + rule / 2, x + m.toast_width - rule / 2, y + h - rule / 2, p.toast, m.radius_toast - rule / 2);
            RectLine(x, y, x + m.toast_width, y + h, t.kind == ToastKind::Error ? p.bad : p.rule, m.radius_toast, rule);
            const float left = x + rule + pad_x, top = y + rule + pad_y;
            const uint32_t tint = t.kind == ToastKind::Success ? p.good : t.kind == ToastKind::Warning ? p.warn : t.kind == ToastKind::Error ? p.bad : p.accent;
            const bool update = t.kind == ToastKind::Update;
            const char *icon = t.kind == ToastKind::Success ? "check" : t.kind == ToastKind::Warning ? "warning" : t.kind == ToastKind::Error ? "error"
                               : update ? "download" : "info";
            Art art;
            art.avatar = t.avatar, art.name = t.avatar_name, art.round = t.image_round;
            art.image = t.image && toast_image ? toast_image(t.image) : 0;
            if (art.Set()) {
                DrawArt(art, left, top, disc);
            } else {
                Disc(left + disc / 2, top + disc / 2, disc / 2, tint, update ? 1.0f : 0.13f);
                Icon(t.icon.empty() ? std::string(icon) : t.icon, left + disc / 2 - 19, top + disc / 2 - 19, 38, update ? p.on_accent : tint);
            }
            if (pressable) {
                if (glyph_w > 0) HintGlyph(Pad::Select, x + m.toast_width - rule - pad_x - glyph_w, y + h / 2, glyph_k);
                toast_boxes_.emplace_back(t.id, Rect{x, y, x + m.toast_width, y + h});
            }
            float ty = top + (content - text_h) / 2;
            const float tx = left + disc + gap;
            for (const std::string &line : title) {
                Text(Weight::Bold, title_em, tx, ty, p.text, line);
                ty += title_line;
            }
            if (!body.empty()) {
                ty += 2;
                for (const std::string &line : body) {
                    Text(Weight::Regular, body_em, tx, ty + (body_line - body_em * kLine) / 2, p.text_muted, line);
                    ty += body_line;
                }
            }
            SetAlpha(keep);
        }
        y += h + m.toast_gap;
    }
}

} // namespace kit
