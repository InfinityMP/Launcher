#pragma once

#include <string>

#include "core/config/DataLocation.h"

namespace infinity::ui {

// Where the launcher keeps its data, for Settings > Data: the folder, how it was chosen, and a move to the user's
// folder or beside the launcher (portable), which happens at the next start.
class IDataFolder {
  public:
    virtual ~IDataFolder() = default;
    virtual core::config::DataFolder Data() const = 0;
    // The launcher's folder can hold its data (it can be written).
    virtual bool CanBePortable() const = 0;
    // Asks infinity.ini for the move; the caller restarts the launcher. false with error.
    virtual bool MoveDataTo(core::config::DataPlace place, std::string *error) = 0;
};

} // namespace infinity::ui