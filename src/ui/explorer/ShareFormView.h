#pragma once

#include <string>
#include <vector>

#include "ui/explorer/Explorer.h"

namespace infinity::ui {

// What a frame of the share's form asked for.
struct ShareFormOut {
    bool connect = false; // Connect (the explorer checks the form, then connects off the window's thread)
    bool close = false;   // Cancel, Back, a tap beside it
    bool forget = false;  // Forget this share (one being edited)
};

// The form that connects to a network share, a popup over the explorer in the settings' rows: the server (a whole
// address pasted there spreads over the fields), the share (empty: the server's shares), a folder in it, the login's
// switch (off: a guest) with the user, password and domain under it, "remember", and the port under Advanced
// (port_settable). passwords_last: the remembered password outlives the launcher (the caption under "remember" says
// which). Its hints go to hints.
ShareFormOut share_form_view(kit::Ui &ui, ExplorerState::ShareFormState &st, const ExplorerText &text, bool port_settable, bool passwords_last,
                             float bottom, std::vector<kit::Hint> &hints);

// What stops the form, in words.
std::string ShareFormProblemText(core::shares::FormProblem p, const ExplorerText &text);

} // namespace infinity::ui
