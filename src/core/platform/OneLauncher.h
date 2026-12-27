#pragma once

#include <filesystem>
#include <memory>

namespace infinity::core::platform {

// One launcher at a time over a data folder: started again while its window is in the system tray (or behind another), it is
// the one there that shows. Held until this goes: gone before the launcher starts itself again, or stays on without a window.
class OneLauncher {
  public:
    explicit OneLauncher(const std::filesystem::path &data_folder);
    ~OneLauncher();
    OneLauncher(const OneLauncher &) = delete;
    OneLauncher &operator=(const OneLauncher &) = delete;

    bool First() const; // no other one was there
    // Not the first: asks the one there to show itself. false when it does not answer within five seconds.
    bool CallTheOther();
    // Whether another one asked since the last time. One that goes on without an answer listens too.
    bool Called();

  private:
    struct Held;
    std::unique_ptr<Held> held_;
};

} // namespace infinity::core::platform
