#pragma once

#include "core/system/Process.h"

namespace infinity::core::system {

// IProcessLauncher for this OS. Windows: CreateProcessW in a job object (stopping it stops every process it started,
// as a setup's compilers); Linux: fork + exec in a process group of its own. Output is read line by line on a thread.
class NativeProcessLauncher final : public IProcessLauncher {
  public:
    std::unique_ptr<IProcess> Start(const ProcessSpec &spec, LineHandler on_line, std::string *error) override;
};

} // namespace infinity::core::system
