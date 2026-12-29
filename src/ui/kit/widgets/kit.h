// The UI kit: one instance (kit::Ui) that draws the MKWMP launcher's widgets on a Dear ImGui draw list and owns
// everything they need between frames: focus and navigation, scroll springs, the modal stack, the toasts and the
// on-screen keyboard. Dear ImGui is the drawing layer only (draw lists and font atlas: no windows, no ImGui widgets,
// no ImGui input), so the same code serves the start screen (SDL_Renderer) and the in-game overlay (Vulkan).
//
// Pure by design: no SDL, no Vulkan, no files, no settings, no plugin API, no globals. The host passes the draw list,
// the target's size, the time and the input (kit_input.h) every frame; several instances can live side by side.
//
// A frame:
//     ui.BeginFrame(draw_list, pixel_w, pixel_h, input);   // input acts on what the last frame drew
//     ... widgets, in stage units (1080 high; ui.W() wide) ...
//     ui.EndFrame();                                       // modals, keyboard and toasts on top; the focus settles
// A widget is identified by a string id, takes its place in stage units and answers with a Reply (activated, focused,
// its size). Every widget that can take the focus is a "stop"; the directions move to the nearest stop that way.
//
// Ported from MKWMP (github.com/anarqz/mkwmp, native/probe/src/ingame/page.cpp: the widget section, the stops and
// navigation, the scroll viewer, the modal, the hint bar and the on-screen keyboard; toasts_exact.cpp; and
// launcher/src/Mkwmp.App/Themes/Controls.xaml for the tile, the dock and the sidebar list; commit 77bbef6), released
// under MIT in this repo by its author. Changed here: the page's globals (g_ui, g_p) are this instance, the palette
// and sizes come from a Theme, activation is answered in the Reply instead of callbacks, the fixed areas became layers
// and groups, and the single modal slot became a stack.
#pragma once

#include <cfloat>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

#include "imgui.h"

#include "kit_anim.h"
#include "kit_input.h"
#include "kit_pads.h"
#include "kit_text.h"
#include "kit_theme.h"
#include "kit_toast.h"

namespace kit {

struct Rect {
    float x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    float W() const { return x1 - x0; }
    float H() const { return y1 - y0; }
    bool Has(float x, float y) const { return x >= x0 && x < x1 && y >= y0 && y < y1; }
};

// The kit's own words (the hosts inject the translated ones) and the names of the keys that stand for each button in
// the hint bar when the keyboard or the mouse was used last (indexed by Pad).
struct Strings {
    std::string ok = "OK", back = "Back", cancel = "Cancel", space = "Space", shift = "Shift", backspace = "Backspace", cursor = "Cursor";
    std::string key_names[static_cast<int>(Pad::Count)] = {"Up", "Down", "Left", "Right", "Enter", "Esc", "X", "F", "Q", "E", "F1", "F2"};
};

// What a widget answers.
struct Reply {
    bool activated = false; // A, Enter, or a tap
    bool changed = false;   // the value it was given changed (toggle, choice, range, text rows)
    bool cleared = false;   // X on it (a binding's cell)
    bool focused = false, hovered = false;
    int step = 0;           // left (-) / right (+) presses it took as its own (a stop with kStopStep)
    bool held = false;      // ... while held over a second (step ten at a time)
    bool tapped = false;    // a pointer tap or drag on it, at tap_x / tap_y (a stop with kStopTap)
    float tap_x = 0, tap_y = 0;
    int cell = -1;          // BindRow: which cell
    float w = 0, h = 0;     // what it took
};

enum StopFlags : unsigned {
    kStopStep = 1u << 0,    // left / right are its own (a slider), not navigation
    kStopClear = 1u << 1,   // X clears it
    kStopTap = 1u << 2,     // a tap answers with the point; pressing and dragging on it keeps answering (no scroll)
    kStopDefault = 1u << 3, // takes the focus when its layer has none
    kStopInert = 1u << 4,   // takes the focus but A does nothing (a disabled row that still reads)
};

enum class ButtonKind : uint8_t { Outline, Primary, Secondary, Ghost, Danger, Bottom };

struct ButtonSpec {
    std::string id, icon, label;
    ButtonKind kind = ButtonKind::Outline;
    float height = 88, pad = 44, min_width = 280, em = 30, width = 0; // width 0: from the content
    bool enabled = true;
    bool is_default = false;
    Weight weight = Weight::SemiBold;
    float radius = 12;
};

enum class RowKind : uint8_t { Plain, Value, Toggle, Chevron };

// A picture in an icon's place: a person's disc (the colour picked from the name, its first letter on it), a texture
// (round, or a square with rounded corners), or the texture over the disc. Not set: the widget draws its icon.
struct Art {
    ImTextureID image = 0;
    bool round = false;
    bool avatar = false;
    std::string name = {}; // avatar: whose
    bool Set() const { return image != 0 || avatar; }
};

struct Caption {
    std::string text;
    uint32_t colour = 0; // 0: the theme's muted text
};

struct RowSpec {
    std::string id, icon, label, value;
    RowKind kind = RowKind::Plain;
    bool enabled = true, destructive = false;
    bool stop = true;    // false: not focusable (a row of information)
    bool on = false;     // Toggle
    bool check = false;  // a tick at the right (the selected option of a list)
    bool dot = false;    // the mark of a value that is not the default
    bool is_default = false;
    float alpha = 1;     // what is at the right
    std::vector<Caption> captions; // under the row
    Art art = {};             // in the icon's place (60 across)
    uint32_t swatch[3] = {};  // a theme's background, surface and accent in the icon's place (swatch[0] 0: none)
    bool busy = false;        // the spinner in the icon's place
    uint32_t state = 0;       // a dot of this colour at the icon's corner (0: none)
    uint32_t value_colour = 0; // the value at the right (0: the accent)
    std::string subtitle = {}; // a second line under the label, muted
    std::string mark = {};     // a solid icon after the label, muted
};

struct RangeSpec {
    std::string id, label;
    float min = 0, max = 100, step = 1;
    std::string value_text; // what to show for the value; empty: the number and `unit`
    std::string unit;
    bool enabled = true, dot = false;
    std::vector<Caption> captions;
};

enum class Charset : uint8_t { Any, Gamertag, Digits, Code }; // Gamertag: A-Z a-z 0-9 _ -; Code: A-Z 0-9, upper case

struct TextSpec {
    std::string id, label, placeholder;
    std::string title, rule; // the keyboard's lines (title empty: the label)
    Charset charset = Charset::Any;
    int max_length = 32, min_length = 0;
    bool enabled = true, dot = false;
    bool password = false; // a dot per character, in the field and on the keyboard
    float field_width = 560;
    std::vector<Caption> captions;
};

// A control binding's row: three cells (key 1, key 2, controller). The kit draws them and says which was pressed (A:
// activated, X: cleared); capturing the key or button is the page's.
struct BindSpec {
    std::string id, label;
    std::string cells[3];
    // A cell with a glyph shows it instead of its text: the controller's cell the button as the family in use draws
    // it (SetPadFamily), a key's cell a mouse button (Glyph::MouseLeft ..; any other glyph there is ignored).
    Glyph glyphs[3] = {Glyph::None, Glyph::None, Glyph::None};
    bool cell_enabled[3] = {true, true, true};
    int capturing = -1; // the cell waiting for a key: outlined in the accent
    bool enabled = true;
    std::vector<Caption> captions;
};

struct TileSpec {
    std::string id, title, subtitle, icon;
    std::string seed;   // picks the gradient ("#0".."#7" directly); empty: the title
    std::string badge;  // a pill at the top right
    std::string footer; // a pill at the bottom
    std::string mark, mark_tip; // a pill in the accent at the top left, and what it means while the pointer is on it
    float progress = -1; // 0..1: a strip at the bottom; below 0: none
    bool alert = false;  // the badge in the pink of updates
    bool enabled = true, is_default = false;
    float width = 372, height = 372;
    ImTextureID image = 0; // a picture instead of the generated art, cropped to fill
    float image_w = 0, image_h = 0;
    Art icon_art = {};     // on the generated art, in the icon's place
    float scale = 0;       // above 0: drawn this much larger from its top-left corner (the caller animates it), not popped
};

struct DockSpec {
    std::string id, icon, label; // the label shows under the button while it has the focus
    uint32_t fill = 0;           // the disc (0: none)
    uint32_t tint = 0;           // the icon (0: the theme's text)
    bool solid = false;          // a "fill.*" icon
    bool dot = false;            // the accent dot at the top right
    bool enabled = true, is_default = false;
    std::string badge = {};      // a count in a pill at the top right, instead of the dot
    std::string tip = {};        // shown while the pointer is over it
    uint32_t badge_colour = 0;   // the pill and the dot (0: the accent)
    Art art = {};                // in the icon's place
};

struct SidebarItem {
    std::string key, title, icon;
    std::string heading;    // a group heading above it
    bool separator = false; // a rule above it
    bool locked = false;
    Art art = {};           // in the icon's place
};

struct Hint {
    Pad button;              // Pad::Count: no glyph; a click on it answers HintPressed(id) instead of pressing a button
    std::string label;
    std::string badge = {};  // a count in a pill after the label (a mod's shortcut on the home)
    bool dot = false;        // ... or the accent dot, when there is no count
    std::string id = {};     // with Pad::Count: what HintPressed answers to
};

// A drawer: a sheet from the right over the dimmed page (or, with height, a popup: a card centred on it), its header
// (icon, title, a muted text at the right) over a rule. BeginDrawer opens its layer (a click beside it answers LayerDismissed(id)); the caller draws the content
// under the header, then EndDrawer.
struct DrawerSpec {
    std::string id;           // the layer's
    std::string icon, title;
    Art art = {};             // in the icon's place
    std::string subtitle = {};
    float width = 1020;
    float bottom = -1;        // the sheet's bottom and the dim's (above the hint bar); below 0: the stage's
    // above 0: a popup instead of a drawer, a card this high (at most the stage's less a margin) centred on the stage
    // with every corner rounded; the header and the rest as a drawer's
    float height = 0;
};

struct ScrollSpec {
    float edge = 90;    // the room kept around the focused stop
    bool bar = true;    // the scroll bar at the right while it scrolls
    float fade = 0;     // the content fades out over this many units at an edge scrolled past
    bool rail = false;  // a navigation list: the right stick does not scroll it
    float bleed = 24;   // how far past its sides it may draw (a focus card is wider than its row)
};

struct ModalAction {
    std::string label;
    ButtonKind kind = ButtonKind::Outline;
    bool enabled = true;
    std::string caption; // under the button
};
struct ModalPara {
    enum Tone : uint8_t { Muted, Plain, Warning };
    std::string text;
    Tone tone = Muted;
};
struct ModalChoice {
    std::string label, caption;
    bool selected = false;
    Art art = {}; // a face or a picture at its left
    std::string mark = {}; // a solid icon after the label
};
// A modal card: a title, a body (its text, then paragraphs in their own tone), a list of options and / or buttons,
// and the Bottom button (Cancel / Close). Back and a tap beside the card answer as the Bottom button.
struct ModalSpec {
    std::string id;
    std::string title, body;
    std::vector<ModalPara> paras;
    std::vector<ModalChoice> choices;
    std::vector<ModalAction> actions;
    std::string bottom;
    bool dismissable = true; // false: Back and the scrim do nothing (a progress)
    bool busy = false;       // a spinner beside the title
};
struct ModalResult {
    enum State : uint8_t { None, Open, Action, Choice, Dismissed } state = None; // Dismissed: Bottom, Back or the scrim
    int index = -1;
};

// What the on-screen keyboard is asked for. Charset::Digits opens the number pad instead of the letters: three
// columns, 1 to 9, then Backspace, 0 and OK, under the same title, field and hint bar.
struct KeyboardSpec {
    std::string owner; // who asked: PollKeyboard(owner) gets the answer
    std::string title, rule, text;
    Charset charset = Charset::Any;
    int max_length = 32, min_length = 0;
    bool password = false; // the field shows a dot per character
    // The field's box on the page. With the keyboard or the mouse in hand it is edited there, in place (typed text,
    // a caret and a selection, the clipboard): no sheet, no number pad. Empty: a box in the middle of the page.
    Rect anchor{};
    float anchor_em = 0;      // the text's size in it (0: from its height)
    float anchor_inset = 22;  // where the text starts in it
};
struct KeyboardResult {
    enum State : uint8_t { None, Open, Accepted, Cancelled } state = None;
    std::string text;
};

// Where the focus and the scroll viewers were: taken when a page is left, given back when it is returned to.
struct FocusMemo {
    std::string focus;
    std::map<std::string, std::string> groups;
    std::map<std::string, float> scroll;
};

class Ui {
  public:
    Ui();
    ~Ui();
    Ui(const Ui &) = delete;
    Ui &operator=(const Ui &) = delete;

    Theme theme;
    Strings strings;
    // The fonts every text is drawn with (kit_text.h BuildFonts). Not owned. The draw list given to BeginFrame must
    // belong to an ImGui context whose atlas is this set's.
    void SetFonts(const FontSet *fonts) { fonts_ = fonts; }
    const FontSet *Fonts() const { return fonts_; }

    // ---- the frame
    void BeginFrame(ImDrawList *dl, float pixel_w, float pixel_h, const Input &input);
    void EndFrame();
    ImDrawList *DrawList() const { return dl_; }
    float W() const { return stage_.w; }       // the stage, in units
    float H() const { return stage_.h; }
    float Scale() const { return stage_.scale; } // pixels per unit
    uint64_t Now() const { return now_; }
    float Dt() const { return dt_; }
    // A value at or above 0 that glides to target (a critically damped spring, glide_time its time constant in seconds),
    // keeping frames coming while it moves; a key seen the first time starts at its target.
    float Follow(const std::string &key, float target, float glide_time = 0.07f);
    Hands hands() const { return hands_; }
    bool PadPresent() const { return pad_present_; }
    // The controller the glyphs are drawn for (kit_pads.h), and which of its face buttons accepts: the host sets them
    // from the device used last and the game's pad_layout and button_icons, as MKW_BUTTON_ICONS = auto does. With one
    // argument the layout is the family's own (EastAccepts for the Switch ones). Keyboard shows key caps whatever is in
    // the player's hands. The default is Generic with SouthAccepts: Xbox letters.
    void SetPadFamily(PadFamily family) { SetPadFamily(family, DefaultFaceLayout(family)); }
    void SetPadFamily(PadFamily family, FaceLayout layout) { pad_family_ = family, face_layout_ = layout; }
    PadFamily Family() const { return pad_family_; }
    FaceLayout Layout() const { return face_layout_; }
    // What the glyphs are drawn as now: Keyboard after a key or the mouse, else the family set.
    PadFamily GlyphFamily() const { return hands_ == Hands::Keyboard || hands_ == Hands::Mouse ? PadFamily::Keyboard : pad_family_; }
    // Xbox letters and PlayStation shapes in their usual colours; off (one ink, as the launcher's bar) by default.
    bool glyph_colours = false;
    // A button the kit had no use for this frame (Back with no modal or keyboard up, X off a clearable stop, a
    // direction with nothing that way, Y, LB, RB, Start, Select): the page's to act on.
    bool Pressed(Pad b) const { return (unhandled_ & Bit(b)) != 0; }
    // Those buttons taken away (Pressed answers false) and given back: what is drawn under a layer that has the
    // input (a drawer over a page) must not act on them.
    uint32_t TakeUnhandled() {
        const uint32_t b = unhandled_;
        unhandled_ = 0;
        return b;
    }
    void PutUnhandled(uint32_t buttons) { unhandled_ = buttons; }
    // A hint without a button (Hint.button Pad::Count) with this id was clicked or tapped since the frame began.
    bool HintPressed(const std::string &id) const;
    // Something will move by itself next frame (an animation, a spring, a toast): a host that sleeps should not.
    bool Animating() const { return animating_ || turning_; }
    // The same without what never ends: the focus ring's turning, a spinner, a caret.
    bool Moving() const { return animating_; }
    // What a page moves by itself, without the kit's own springs and tweens.
    void Move() { animating_ = true; }
    // Whether the ring turns: not in a window the player is not in.
    void TurnRing(bool on) { ring_turns_ = on; }

    // ---- focus
    const std::string &Focus() const;
    void SetFocus(const std::string &id);
    bool Focused(const std::string &id) const; // of the layer being drawn
    FocusMemo Remember() const;
    void Restore(const FocusMemo &memo);

    // ---- layers and groups
    // A layer takes all input while it is the last one drawn (a side panel, a drawer; the kit's modals and keyboard
    // are layers of their own above every page layer). Its focus is remembered while it is up and the layer under it
    // gets its own back when it goes. `body`: its card; with `scrim`, a tap outside it answers LayerDismissed.
    void BeginLayer(const std::string &id, const Rect &body, bool scrim = false);
    void EndLayer();
    bool LayerDismissed(const std::string &id) const { return !dismissed_layer_.empty() && dismissed_layer_ == id; }
    // Stops drawn between these are one group: moving into it from outside returns to the stop it had last.
    void BeginGroup(const std::string &id);
    void EndGroup();

    // ---- a stop of a widget drawn by the caller
    Reply Stop(const std::string &id, const Rect &r, unsigned flags = 0);

    // ---- painting, in stage units
    ImVec2 P(float x, float y) const { return ImVec2(x * stage_.scale, y * stage_.scale); }
    ImU32 C(uint32_t argb, float a = 1) const { return Col(argb, a * alpha_); }
    float Alpha() const { return alpha_; }
    float SetAlpha(float a) { const float old = alpha_; alpha_ = a; return old; } // multiplies everything drawn; returns the old one
    float TextWidth(Weight w, float em, const std::string &t) const;
    void Text(Weight w, float em, float x, float y, uint32_t col, const std::string &t, float a = 1);
    void TextFit(Weight w, float em, float x, float y, uint32_t col, const std::string &t, float max, float a = 1); // one line, cut with "…"
    // As TextFit, for the name of the stop `id`: while that stop has the focus or the pointer, a name too long for its
    // place moves sideways in it, to its end and back, so all of it can be read.
    void TextRoll(const std::string &id, Weight w, float em, float x, float y, uint32_t col, const std::string &t, float max, float a = 1);
    std::vector<std::string> Lines(Weight w, float em, const std::string &t, float max) const;
    // Wrapped text, each line `line_h` high; its height.
    float TextWrap(Weight w, float em, float x, float y, uint32_t col, const std::string &t, float max, float line_h, float a = 1);
    void RectFill(float x0, float y0, float x1, float y1, uint32_t col, float r = 0, float a = 1, ImDrawFlags flags = 0);
    void RectLine(float x0, float y0, float x1, float y1, uint32_t col, float r, float w, float a = 1); // the outline inside the edge
    void RectGradient(float x0, float y0, float x1, float y1, uint32_t from, uint32_t to, float r, float a = 1); // top left to bottom right
    void Disc(float cx, float cy, float r, uint32_t col, float a = 1);
    void Icon(const std::string &name, float x, float y, float size, uint32_t col, float stroke = 2.0f, float a = 1);
    void IconFill(const std::string &name, float x, float y, float size, uint32_t col, uint32_t hole, float a = 1);
    // A picture in an icon's place, size across with its top left at x, y. Nothing when it is not set.
    void DrawArt(const Art &art, float x, float y, float size, float a = 1);
    // Top colour to bottom colour, straight down (a banner fading into the page).
    void RectFade(float x0, float y0, float x1, float y1, uint32_t top, uint32_t bottom, float a = 1);
    // Left colour to right colour, straight across.
    void RectSweep(float x0, float y0, float x1, float y1, uint32_t left, uint32_t right, float a = 1);
    // A picture filling the rectangle, cropped (centred) to keep its shape; image_w/h: its size in pixels.
    void Image(ImTextureID image, float image_w, float image_h, float x0, float y0, float x1, float y1, float r = 0, float a = 1,
               ImDrawFlags flags = 0);
    // A controller's picture in a box of size at x, y (kit_pads.h DrawPadPicture; the fonts are the Ui's).
    void PadPicture(PadFamily family, float x, float y, float size, PadPictureOptions options = PadPictureOptions());
    // A button's glyph size high with its left at x, centred on cy, as amily labels it: its width.
    float ButtonGlyphWidth(PadFamily family, Glyph glyph, float size = 42, const char *key = nullptr) const;
    float ButtonGlyph(PadFamily family, Glyph glyph, float x, float cy, float size = 42, float a = 1, const char *key = nullptr);
    // What was drawn since a mark, moved afterwards (a slide, a pop, a fade).
    int Mark() const;
    void Shift(int from, float dx, float dy, float alpha = 1);
    void ScaleAbout(int from, float cx, float cy, float k);
    // The focus card over a stop: the faint halo, the fill (0: none), the turning gradient ring.
    void FocusRing(float x0, float y0, float x1, float y1, float radius, uint32_t fill, float thickness = 5);
    // Light around a rounded box, behind what is drawn on it next: the ring's turning colours mixed with tint (0: them
    // alone), brightest at the edge and gone spread units out. A box without size is a round halo.
    void Glow(float x0, float y0, float x1, float y1, float radius, float spread, uint32_t tint, float a = 1);
    // Rays of light from a point, count of them, the first at angle (radians), gone at reach.
    void Rays(float cx, float cy, float reach, int count, float angle, uint32_t col, float a = 1);
    // The pointer's wash over a stop drawn by the caller (darker while pressed there), never on the focused one.
    void HoverFill(const std::string &id, float x0, float y0, float x1, float y1, float r, ImDrawFlags flags = 0);
    void Spinner(float cx, float cy, float size = 44);
    void Switch(const std::string &id, float x, float cy, bool on, float a = 1); // 76 x 42

    // ---- scrolling: draw the content at y - offset between the two; EndScroll takes how high the content was
    float BeginScroll(const std::string &key, const Rect &view, const ScrollSpec &spec = ScrollSpec());
    void EndScroll(float content_height);
    // A line of stops that may be wider than its place (a page's tabs), inside a scroll viewer or not: draw it at
    // x - offset between the two. The wheel over it and a sideways drag move it; its ends fade while there is more that
    // way. `shown`: the one that is chosen, kept in view whenever it changes, and where it was drawn. bleed: how far over and
    // under the line it may draw (a focus card is higher than its stop).
    float BeginStrip(const std::string &key, const Rect &view, float bleed = 24);
    void EndStrip(float content_width, const std::string &shown, const Rect &shown_at);

    // ---- widgets (x, y: the top left; rows run from x0 to x1)
    float ButtonWidth(const ButtonSpec &b) const;
    Reply Button(const ButtonSpec &b, float x, float y);
    Reply Row(const RowSpec &r, float x0, float y, float x1);
    Reply ToggleRow(RowSpec r, bool *on, float x0, float y, float x1);
    Reply ActionRow(RowSpec r, float x0, float y, float x1);
    // A is a list of the options in a modal; the row shows the chosen one.
    Reply ChoiceRow(RowSpec r, const std::vector<std::string> &options, int *index, float x0, float y, float x1);
    Reply RangeRow(const RangeSpec &r, float *value, float x0, float y, float x1);
    // A opens the on-screen keyboard.
    Reply TextRow(const TextSpec &t, std::string *value, float x0, float y, float x1);
    float BindHeader(const std::string (&heads)[3], float x0, float y, float x1); // Infinity: the names over BindRow's cells; its height
    Reply BindRow(const BindSpec &b, float x0, float y, float x1);
    float Section(const std::string &text, float x0, float y, float x1, float top = 44); // its height
    float Note(const std::string &text, float x0, float y, float x1, uint32_t colour = 0); // a caption paragraph; its height
    void PageHeader(const std::string &icon, const std::string &title);
    Reply Tile(const TileSpec &t, float x, float y);
    Reply DockButton(const DockSpec &d, float x, float y);
    // The dock: the pill and its buttons, centred on cx with its top at y. The index of the one activated, or -1.
    int Dock(const std::string &id, const std::vector<DockSpec> &buttons, float cx, float y);
    // From the dock's top to the bottom of the focused button's label under it: the room to keep for it.
    // A small warning pill (its icon and a word) ending at x1, centred on cy, that is a stop: while it is hovered or
    // has the focus, its tip shows under it, over everything (a community service in an official one's place).
    Reply AlertBadge(const std::string &id, const std::string &text, const std::string &tip, float x1, float cy);
    struct BadgeSpec {
        std::string id, icon, text, tip;
        uint32_t colour = 0;  // 0: the accent
        float progress = -1;  // 0..1: a bar along its bottom; below 0: none
        bool busy = false;    // the spinner in the icon's place
    };
    Reply Badge(const BadgeSpec &b, float x1, float cy);
    // Whether the pointer is on that part of the stop id.
    bool HoveredAt(const std::string &id, const Rect &part) const { return Hovered(id) && part.Has(mx_, my_); }
    // A pill in the accent with a word, its top left at x, y; where it is.
    Rect MarkPill(const std::string &text, float x, float y, float em);
    // A tip under (or over) anchor, drawn over everything at the frame's end: a widget the pointer or the focus is on.
    void ShowTip(const std::string &text, const Rect &anchor) { tip_ = {text, anchor, true}; }
    // The same for a mark, which warns of nothing: over it, in the accent. from_left: from the mark's left edge on, else up to its right one.
    void ShowMarkTip(const std::string &text, const Rect &anchor, bool from_left = true) { tip_ = {text, anchor, true, true, from_left}; }
    float DockHeight() const { return theme.m.dock_pad_y + theme.m.dock_button + kDockLabelDrop; }
    static constexpr float kDockLabelDrop = 66; // a button's label ends this far under the button
    // The navigation list of a [sidebar | content] page. Moving the focus onto an entry selects it: the index of the
    // newly selected entry, or -1.
    int Sidebar(const std::string &id, const std::vector<SidebarItem> &items, int selected, const Rect &area);
    // The hint bar at the bottom of the stage (or with its top at `top`): what is in the player's hands at the left,
    // the hints at the right. A hint is a button for the pointer.
    void HintBar(const std::vector<Hint> &hints, float top = -1, bool picture = true, float k = 1);
    // The hints alone, right to left from x1, centred on cy (a card's own hints).
    void HintRow(const std::vector<Hint> &hints, float x1, float cy, float k = 1);
    // A button's glyph alone, a button for the pointer as a hint is (what LB and RB do, at the ends of the tabs). Its width.
    float ButtonHint(Pad b, float x, float cy, float k = 1);
    float ButtonHintWidth(Pad b, float k = 1) const { return 28 * k + HintGlyphWidth(b, k); }
    // A drawer (DrawerSpec): the dim, its layer, the sheet and its header. Its body; the content goes from the
    // header's bottom (theme.m.header) down.
    Rect BeginDrawer(const DrawerSpec &d);
    void EndDrawer() { EndLayer(); }

    // ---- the modal stack (drawn in EndFrame, the last opened on top)
    void OpenModal(const ModalSpec &m);
    void CloseModal(const std::string &id);
    bool ModalOpen(const std::string &id) const;
    bool AnyModal() const { return !modals_.empty(); }
    // Open while it is up; once, what closed it; then None.
    ModalResult PollModal(const std::string &id);

    // ---- the on-screen keyboard (one at a time, above the modals); the number pad for Charset::Digits
    void OpenKeyboard(const KeyboardSpec &k);
    void CloseKeyboard();
    bool KeyboardOpen() const { return kb_.open; }
    bool KeyboardShown() const { return kb_.at != 0; } // open, or its sheet still sliding away
    // anchor: where the owner's field is this frame (a field edited in place follows it).
    KeyboardResult PollKeyboard(const std::string &owner, const Rect *anchor = nullptr);
    // Edited in place (the keyboard or the mouse in hand): the host gives typed text (Input::text) and the clipboard.
    bool KeyboardInPlace() const { return kb_.open && kb_.in_place; }
    void SetClipboard(IClipboard *clipboard) { clipboard_ = clipboard; }

    // ---- toasts (drawn in EndFrame at the top right; Add is safe from any thread)
    ToastStack toasts;
    void Toast(const ToastSpec &t) { toasts.Add(t); }
    // The id of a pressable toast the player pressed since the last call ("" none): a tap or a click on its card, or
    // Pad::Select for the newest one, whatever layer is on top. Its card goes.
    // of: only one whose id begins so (another's stays for whoever made it).
    std::string TakeToastPress(std::string_view of = {}) {
        std::string id;
        if (!toast_pressed_.starts_with(of)) return id;
        id.swap(toast_pressed_);
        return id;
    }
    // A pressable toast's card is under this point (pixels of the target), as the last frame drew it: a host that
    // feeds two Uis one pointer gives a press there to this one only.
    bool OverToast(float pixel_x, float pixel_y) const { return !ToastBoxAt(pixel_x / stage_.scale, pixel_y / stage_.scale).empty(); }
    bool PressableToast() const { return !toast_boxes_.empty(); } // one is on screen
    // A pressable card names the button that presses it. false: it does not (the host has no input to give now).
    bool toast_hints = true;
    // A toast's picture by the host's handle, asked every frame the card is drawn; unset: no pictures.
    ImTextureID (*toast_image)(uint32_t handle) = nullptr;

  private:
    struct StopBox {
        std::string id, group;
        Rect r;
        float vx0 = -FLT_MAX, vx1 = FLT_MAX; // what of it can be seen (a strip's clip, a scroll viewer's)
        float vy0 = -FLT_MAX, vy1 = FLT_MAX;
        uint32_t layer = 0;
        unsigned flags = 0;
    };
    struct HintBox {
        Rect r;
        Pad button = Pad::Accept;
        uint32_t layer = 0;
        std::string id; // a hint without a button
    };
    struct RegionBox {
        std::string key;
        Rect r;
        float max = 0;
        uint32_t layer = 0;
        bool rail = false;
        bool across = false; // a strip: it moves sideways
    };
    struct Strip { // the one being drawn
        std::string key;
        Rect view;
        int first_vtx = 0;
        float clip_x0 = 0, clip_x1 = 0;
        bool open = false;
    };
    struct Region {
        std::string key;
        Rect view;
        ScrollSpec spec;
        size_t first_stop = 0;
        int first_vtx = 0;
        float clip_y0 = 0, clip_y1 = 0;
    };
    struct Layer {
        std::string id, saved_group;
        uint32_t uid = 0;
        Rect body;
        bool scrim = false;
        int kind = 0; // 0 a page's, 1 a modal, 2 the keyboard
    };
    struct LayerMem {
        std::string focus;
        std::map<std::string, std::string> groups; // the stop each group had last
    };
    struct Event {
        enum Type : uint8_t { Activate, Clear, Step, Tap } type = Activate;
        std::string id;
        int dir = 0;
        bool held = false;
        float x = 0, y = 0;
    };
    struct Modal {
        ModalSpec spec;
        uint64_t opened_at = 0;
    };
    struct Keyboard {
        bool open = false;
        uint64_t at = 0; // its slide (in 240 ms, out 180 ms)
        KeyboardSpec spec;
        std::string text;
        size_t cursor = 0; // where typing goes: a byte of text, between two whole characters
        int shift = 0;     // 0 off, 1 the next letter, 2 locked
        bool in_place = false;   // edited in its field, no sheet
        size_t select = 0;       // the selection's other end (== cursor: none)
        bool dragging = false;   // the pointer is selecting
        float slide = 0;         // how far the text is moved left to keep the caret in the box
        uint64_t typed_at = 0;   // the caret shows steadily for a moment after typing
        std::vector<std::pair<std::string, size_t>> undo, redo;
        int edit = 0;            // what the last change was (typing, erasing): a run of one kind is one undo
        uint64_t edit_at = 0;
        Rect box{};              // where it was drawn in place, its text's size and inset
        float em = 0, inset = 0;
    };
    struct TweenSlot {
        Tween tween;
        uint64_t used = 0;
    };
    struct RollSlot { // a name moving in its place
        uint64_t since = 0, frame = 0;
    };

    // kit_ui.cpp
    ImFont *Font(Weight w, float em) const { return FontFor(fonts_, w, em); }
    uint32_t CurrentLayer() const;
    void PushLayer(const std::string &id, const Rect &body, bool scrim, int kind);
    void PopLayer();
    void SetLayerBody(const Rect &body);
    void DropLayer(uint32_t uid);
    const StopBox *FindStop(const std::vector<StopBox> &stops, const std::string &id, uint32_t layer) const;
    const StopBox *DefaultStop(const std::vector<StopBox> &stops, uint32_t layer) const;
    const StopBox *StopAt(float x, float y) const;
    const HintBox *HintAt(float x, float y) const;
    static std::string HintKey(const HintBox *h) { return h ? std::to_string(static_cast<int>(h->button)) + ":" + h->id : std::string(); }
    const RegionBox *RegionAt(float x, float y, bool across = false) const;
    void Wheel(float notches);
    const StopBox *Nearest(const StopBox &from, Pad dir) const;
    void MoveFocus(uint32_t layer, const std::string &id, const std::string &group);
    void ProcessInput(const Input &in);
    void HandleButton(Pad b, bool held);
    void HandleDirections(const Input &in);
    void HandlePointer(const Input &in);
    void StickScroll(const Input &in);
    void BackOnTop();
    void Emit(int type, const std::string &id, int dir = 0, bool held = false, float x = 0, float y = 0);
    bool Take(int type, const std::string &id, Event *out = nullptr);
    bool Hovered(const std::string &id) const;
    float TweenTo(const std::string &key, float to, float duration_ms);
    ImU32 RingColour(float u, float v, float alpha) const;
    void GradientStroke(float x0, float y0, float x1, float y1, float r, float width, float alpha, float bx0, float by0, float bx1, float by1);
    void FadeEdges(int from, float top, float bottom, float fade, bool at_top, bool at_bottom, bool across = false);
    // kit_widgets.cpp
    float Captions(const std::vector<Caption> &captions, float x0, float y, float x1); // under a row at y: the whole height
    GlyphStyle GlyphLook(float a, const char *key) const;
    float HintGlyphWidth(Pad b, float k) const;
    float HintGlyph(Pad b, float x, float cy, float k);
    // kit_layers.cpp
    void DrawModals();
    void DrawModal(const Modal &m);
    void FinishModal(const std::string &id, ModalResult::State state, int index);
    void DrawKeyboard();
    void DrawToasts();
    void DrawTip();
    struct Tip {
        std::string text;
        Rect anchor;
        bool set = false, mark = false, from_left = false; // ShowMarkTip
    } tip_; // this frame's (AlertBadge), drawn last
    const std::string &ToastBoxAt(float x, float y) const;
    void PressToast(const std::string &id);
    bool KbAllowed(const std::string &c) const;
    bool KbCanAccept() const;
    void KbType(const std::string &typed);
    void KbBackspace();
    void KbShift();
    void KbMove(int by);      // the cursor, by whole characters (- left, + right)
    void KbMoveTo(bool end);  // the cursor to the text's start or end
    void KbDelete();          // the character after the cursor
    void KbAccept();
    void KbKey(const KeyPress &key);
    void KbKeyInPlace(const KeyPress &key);
    void KbText(const std::string &utf8);       // typed text, each character by the field's rules
    bool KbEraseSelection();                     // false: nothing was selected
    std::string KbSelected() const;
    void KbRemember(int kind = 0);               // the text as it is, for Ctrl+Z (a run of one kind of change: once)
    void KbWord(int dir, bool select);           // the cursor to the next word's start (+) or this one's (-)
    void DrawKeyboardInPlace();
    size_t KbIndexAt(float x) const;             // the cursor place nearest x in the field edited in place

    const FontSet *fonts_ = nullptr;
    ImDrawList *dl_ = nullptr;
    Stage stage_;
    float alpha_ = 1;
    uint64_t now_ = 0, last_now_ = 0, frame_ = 0;
    float dt_ = 0;
    bool drawing_ = false, animating_ = false, turning_ = false, ring_turns_ = true;
    float ring_angle_ = 0;
    const std::string none_;

    // focus and layers: stack_ is what the last frame drew (the base layer first, the one taking input last), seen_
    // what this frame has drawn so far; each layer's focus lives in mem_ by its uid for as long as the layer is up
    std::vector<Layer> stack_, seen_;
    std::vector<int> open_;        // the layers begun and not ended, as indexes into seen_
    std::vector<uint32_t> closed_; // closed while being drawn
    std::map<uint32_t, LayerMem> mem_;
    std::string group_;
    uint64_t focus_at_ = 0;
    std::vector<StopBox> stops_, prev_stops_;
    std::vector<HintBox> hints_, prev_hints_;
    std::vector<RegionBox> regions_, prev_regions_;
    std::vector<Region> region_stack_;
    float clip_x0_ = -FLT_MAX, clip_x1_ = FLT_MAX, clip_y0_ = -FLT_MAX, clip_y1_ = FLT_MAX;
    Strip strip_;
    std::vector<Event> events_;
    uint32_t unhandled_ = 0;
    std::string dismissed_layer_;

    // input
    Hands hands_ = Hands::Gamepad;
    bool pad_present_ = false;
    PadFamily pad_family_ = PadFamily::Generic;
    FaceLayout face_layout_ = FaceLayout::SouthAccepts;
    uint32_t dirs_prev_ = 0;
    Pad rep_dir_ = Pad::Count;
    uint64_t rep_since_ = 0, rep_next_ = 0;
    bool mouse_known_ = false, pressed_ = false, dragged_ = false, was_down_ = false;
    float mx_ = 0, my_ = 0, moved_x_ = 0, moved_y_ = 0, press_x_ = 0, press_y_ = 0, drag_x_ = 0, drag_y_ = 0;
    std::string press_id_, drag_region_, hover_;
    bool press_scrim_ = false, press_tap_ = false;
    std::string press_hint_, hover_hint_; // HintKey of the hint under the press, the pointer
    std::vector<std::string> hints_pressed_; // the ids of hints without a button clicked this frame
    uint64_t scrolled_at_ = 0, stick_since_ = 0;
    uint64_t strip_wheel_at_ = 0; // when the wheel last moved a strip

    // what lives between frames
    std::map<std::string, Spring> scroll_;
    std::map<std::string, std::string> strip_shown_; // what each strip was last moved to show, and its width then
    std::map<std::string, Spring> follows_;
    std::map<std::string, TweenSlot> tweens_;
    std::map<std::string, RollSlot> rolls_; // by the stop's id and the name
    std::vector<Modal> modals_;
    std::vector<std::pair<std::string, ModalResult>> modal_results_;
    Keyboard kb_;
    std::vector<std::pair<std::string, Rect>> toast_boxes_; // the pressable cards the last frame drew, the newest last
    std::string toast_pressed_, press_toast_;               // pressed and not taken yet; the pointer went down on it
    std::string kb_result_owner_;
    IClipboard *clipboard_ = nullptr;
    KeyboardResult kb_result_;
};

// How far left a name is, `over` wider than its place, `ms` after it began to move (Ui::TextRoll): still for a moment,
// to its end, still there, back.
float RollAt(uint64_t ms, float over);

} // namespace kit
