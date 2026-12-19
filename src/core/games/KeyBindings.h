#pragma once

#include <array>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "core/games/RecompManifest.h"

namespace infinity::core::games {

// The names a recomp's settings file gives the keys, the mouse buttons ("space", "lshift", "mouse_l", "num_add") and a
// controller's buttons by their place ("south", "zl", "dpad_up"): mkw-recomp's. F1, F8, F10, F11 and Esc have none, they
// belong to its menu and its window.
bool IsKeyName(std::string_view name);
bool IsPadName(std::string_view name);

// The keys and the controller button of each action a game lets the player choose (the settings with a "bind"), with the
// rules of the recomp's own page, so a file written by either reads the same in the other:
//   - a key is of one action: given to another, it leaves the one that had it;
//   - a controller button is swapped with the one it replaces;
//   - a chosen controller button is a physical one: once any is chosen, the buttons that the layout (A at the right, as
//     Nintendo's, or at the bottom, as Xbox's) moves are written as they are now, the same in both layouts;
//   - an action back at its defaults has no line.
// A line is "key:<name>" and "pad:<name>" entries, "key:default" / "pad:default" for a part at its defaults, or "none".
//
// The rules are those of mkw-recomp's runtime/input/input_map.c, v0.1.26 (github.com/adriadam10/mkw-recomp, MIT).
class KeyBindings {
  public:
    // The manifest must outlive this.
    explicit KeyBindings(const RecompManifest &manifest);

    bool Empty() const { return actions_.empty(); }
    // What the settings file says for an action; "" its defaults. A line with nothing valid in it changes nothing.
    void Read(std::string_view id, std::string_view line);
    // The line that gives the action what it has now: "" when that is its defaults.
    std::string Line(std::string_view id) const;

    const std::vector<std::string> &Keys(std::string_view id) const;
    const std::vector<std::string> &Pads(std::string_view id, PadLayout layout) const;

    // The action's key number slot is this one ("" removes it). The action that lost it, "" when none did.
    std::string SetKey(std::string_view id, std::size_t slot, const std::string &key);
    // The action's controller button, in the layout in use, is this one ("" none). The action it was swapped with, "" none.
    std::string SetPad(std::string_view id, PadLayout layout, const std::string &pad);
    void Reset();

  private:
    static constexpr std::size_t kLayouts = 2;
    struct Action {
        const ManifestSetting *setting = nullptr;
        std::vector<std::string> keys;
        std::array<std::vector<std::string>, kLayouts> pads;
        const ManifestBind &Bind() const { return *setting->bind; }
    };
    Action *Find(std::string_view id);
    const Action *Find(std::string_view id) const;
    static void ToDefaults(Action &a);
    bool PadsAtDefaults(std::size_t layout) const;

    std::vector<Action> actions_;
};

} // namespace infinity::core::games
