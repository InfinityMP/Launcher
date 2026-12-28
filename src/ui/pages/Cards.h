#pragma once

#include <cstdint>
#include <string>

#include "ui/kit/widgets/kit.h"

// What the game page's cards are made of, drawn with the kit's primitives: colours mixed from the palette, a card that
// is a stop (its focus ring, its pointer wash), a chip (a rounded pill with an optional face), a grade's badge.
namespace infinity::ui::cards {

uint32_t Mix(uint32_t a, uint32_t b, float t);       // a to b, alpha from a
uint32_t WithAlpha(uint32_t argb, float alpha);
uint32_t OnColour(uint32_t fill);                      // dark or white: what reads on the fill
// A rounded card at r, outlined when outline's alpha is not 0; a stop with id when id is not empty: focused, its ring.
// wash false: no pointer wash here (a card drawing over its fill washes it itself, ui.HoverFill, once on top).
kit::Reply Card(kit::Ui &ui, const std::string &id, const kit::Rect &r, uint32_t fill, uint32_t outline = 0, float radius = 22,
                unsigned flags = 0, bool wash = true);
struct Chip {
    std::string text;
    uint32_t fill = 0, fg = 0;
    kit::Art face = {};      // a face at its left
    uint32_t dot = 0;        // a dot at its left (0: none)
    const char *mark = "";   // a solid icon at its right ("": none)
    float em = 22, height = 44;
    kit::Weight weight = kit::Weight::SemiBold;
};
float ChipWidth(const kit::Ui &ui, const Chip &c);
float DrawChip(kit::Ui &ui, const Chip &c, float x, float y); // its width
kit::Rect ChipMark(const kit::Ui &ui, const Chip &c, float x, float y); // where its mark is
// A ranked game's grade ("S+", "B-"): the letter's hue, as the portal paints it
uint32_t GradeHue(const std::string &grade);
float DrawGrade(kit::Ui &ui, const std::string &grade, float x, float cy, float em = 24); // its width
std::string Thousands(int64_t value); // 5675 -> "5,675"
// A number of a game's own leaderboard: "1,200", or a time (milliseconds) as "1:23.456", from an hour on as "1:30:00".
std::string Amount(int64_t value, bool time);

// "Something is new behind this": a small red dot in the top right corner of a pill.
void NewsDot(kit::Ui &ui, const kit::Rect &pill);

// A state in a pill: a dot of its colour and its word, at most max wide (the word cut with "…"); its height is 36.
void StateChip(kit::Ui &ui, const std::string &text, uint32_t dot, float x, float y, float max);

// A game's portrait card: its box art (an icon on a plain fill without one) over its name and its state, a badge at the
// art's top right, a progress strip at the art's foot. A stop with its id.
struct Cover {
    std::string id, name, state, badge;
    std::string fresh;          // "NEW", in a lit pill at the art's top left ("": none)
    std::string mark, mark_tip; // a pill at the art's bottom left, and what it means: while the pointer is on it
    bool mark_told = false;     // and while the card has the focus
    bool faded = false;         // its art dimmed: a game that cannot be had yet
    uint32_t dot = 0;           // the state's dot (0: the faint text colour)
    ImTextureID image = 0;
    float image_w = 0, image_h = 0;
    std::string icon = "play"; // without art
    float progress = -1;        // 0..1: a strip at the art's foot; below 0: none
    unsigned flags = 0;         // the stop's (kit::kStopDefault)
};
float CoverHeight(float width);
kit::Reply DrawCover(kit::Ui &ui, const Cover &c, float x, float y, float width);

// What says a game is new: light breathing around its card (drawn before any card, so the ones beside it stay clean),
// in the game's colour, and the pill with the word, its width.
void NewGlow(kit::Ui &ui, const kit::Rect &r, uint32_t accent, float radius = 20);
float NewPill(kit::Ui &ui, const std::string &text, float x, float y, float em = 20);

} // namespace infinity::ui::cards
