#pragma once

#include "ui/nav/FirstRun.h"

namespace infinity::ui {

// The welcome's steps, in order.
enum class WelcomeStep { Welcome, Language, Looks, Discord };

// Where the welcome is: from Welcome on a first run, else straight at Sign in with Discord (a player who signed out),
// who can still go back to the others. Leaving the look for the sign-in keeps the first run as done.
class WelcomeFlow {
  public:
    static constexpr int kSteps = 4;

    explicit WelcomeFlow(IFirstRun &first_run);

    WelcomeStep Step() const { return step_; }
    int Index() const { return static_cast<int>(step_); }
    // On to the next step (nothing on the last).
    void Next();
    // Back to the one before: false on the first.
    bool Back();

  private:
    IFirstRun &first_run_;
    WelcomeStep step_;
};

} // namespace infinity::ui
