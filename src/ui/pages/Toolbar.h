#pragma once

#include <string>
#include <vector>

#include "ui/kit/widgets/kit.h"

// A page's row of small controls (after mkw-recomp's Get Mods header), drawn with the kit's own pieces: small buttons,
// a switch with its name, a search field, and a row of sub-tabs as the game page's tabs, smaller.
namespace infinity::ui::toolbar {

constexpr float kHeight = 60; // every control of the row
constexpr float kGap = 12;    // between two of them

// A small button of the row: an outline in the text's colour, its icon and label.
kit::ButtonSpec Small(const std::string &id, const std::string &icon, const std::string &label, bool enabled = true);

// A setting that is on or off, as a small button with the kit's switch after its label: A or a click flips it
// (changed). Its width is SwitchWidth's.
float SwitchWidth(const kit::Ui &ui, const std::string &label);
kit::Reply Switch(kit::Ui &ui, const std::string &id, const std::string &label, bool *on, float x, float y, bool enabled = true);

// A search field from x0 to x1: a magnifier, then the text or, faint, its placeholder, in a box as a text row's
// field. A opens the on-screen keyboard (t's title, its length); its OK puts the text in value (changed).
kit::Reply SearchField(kit::Ui &ui, const kit::TextSpec &t, std::string *value, float x0, float y, float x1);

// A row of sub-tabs under a page's tabs: pills, the one shown filled in the accent; moving the focus onto one, or a
// click, shows it. Its height, the space under it included.
struct SubTab {
    std::string id, icon, label;
};
float SubTabs(kit::Ui &ui, const std::string &group, const std::vector<SubTab> &tabs, int *shown, uint32_t accent, float x0, float y);

} // namespace infinity::ui::toolbar
