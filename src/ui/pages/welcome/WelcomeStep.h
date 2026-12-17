#pragma once

#include <cstdint>
#include <string>

#include "ui/kit/widgets/kit.h"

namespace infinity::ui {

// One step of the welcome. The page draws the steps along the top, Back and Continue under the step, and the step in
// a centred column between them.
class IWelcomeStep {
  public:
    virtual ~IWelcomeStep() = default;
    // Its name in the steps along the top.
    virtual std::string Name() const = 0;
    // Draws it in the column x0..x1 from y; view_h: how high the column is seen (a step may centre itself in it). Its
    // height.
    virtual float Frame(kit::Ui &ui, float x0, float y, float x1, float view_h) = 0;
    // What Continue says; empty: no Continue (the step goes on by itself).
    virtual std::string NextLabel() const = 0;
    // Something of its own under way (a sign-in): Back cancels it, and the page's Back steps aside meanwhile.
    virtual bool Busy() const { return false; }
    virtual void Cancel() {}
};

// What the steps are drawn with.
namespace welcome {

// Wrapped lines, each centred on cx; their height.
float CentredText(kit::Ui &ui, kit::Weight weight, float em, float cx, float y, uint32_t colour, const std::string &text, float max, float line_h);
// A step's title and the line under it, centred on the column; their height.
float Heading(kit::Ui &ui, const std::string &title, const std::string &body, float x0, float y, float x1);
// A card that is one of a few choices: a stop (the focus starts on the chosen one), outlined in the accent while
// chosen. Its content is the caller's, then ChosenTick.
kit::Reply ChoiceCard(kit::Ui &ui, const std::string &id, const kit::Rect &r, bool chosen);
// The chosen card's tick: the accent disc centred on cx, cy.
void ChosenTick(kit::Ui &ui, float cx, float cy);

} // namespace welcome

} // namespace infinity::ui
