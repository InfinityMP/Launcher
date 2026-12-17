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
kit::Reply Card(kit::Ui &ui, const std::string &id, const kit::Rect &r, uint32_t fill, uint32_t outline = 0, float radius = 22,
                unsigned flags = 0);
struct Chip {
    std::string text;
    uint32_t fill = 0, fg = 0;
    kit::Art face = {};      // a face at its left
    uint32_t dot = 0;        // a dot at its left (0: none)
    float em = 22, height = 44;
    kit::Weight weight = kit::Weight::SemiBold;
};
float ChipWidth(const kit::Ui &ui, const Chip &c);
float DrawChip(kit::Ui &ui, const Chip &c, float x, float y); // its width
// A ranked game's grade ("S+", "B-"): the letter's hue, as the portal paints it
uint32_t GradeHue(const std::string &grade);
float DrawGrade(kit::Ui &ui, const std::string &grade, float x, float cy, float em = 24); // its width
std::string Thousands(int value); // 5675 -> "5,675"

} // namespace infinity::ui::cards
