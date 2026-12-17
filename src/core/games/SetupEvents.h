#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "core/games/GameDescriptor.h"

namespace infinity::core::games {

// One thing a recomp's setup said on its standard output, the same whatever recomp it was.
struct SetupEvent {
    enum class Kind {
        Steps,     // how many steps there are (count)
        Step,      // a step starts (step: its name; label: what to show, when the recomp says)
        Progress,  // fraction 0..1 of the current step (or of the whole setup when whole is true)
        Info,      // a line to show under the progress bar (label)
        Skip,      // a step already done (step)
        Done,      // finished
        Error,     // failed: code (the recomp's error code) and label (its detail)
    };
    Kind kind = Kind::Info;
    std::string step;
    std::string label;
    std::string code;
    double fraction = 0;
    bool whole = false;
    int count = 0;
};

// Reads one recomp's setup output, line by line. A line it does not know is no event (nullopt), never an error.
class ISetupProtocolParser {
  public:
    virtual ~ISetupProtocolParser() = default;
    virtual std::optional<SetupEvent> Parse(std::string_view line) = 0;
};

// mkw-recomp prepare.py: "step <id>", "skip <id>", "progress <done> <total>", "done", "error <code> <detail>".
// SpaceAnimalsRecomp preparer.py: "@etapes a,b,c", "@etape <id>", "@progres <0..1>", "@info <text>", "@ok <id>",
// "@saute <id>", "@fini <seconds>", "@erreur <text>".
// mtf-recompiled installer: one JSON object a line: {"type":"start","steps":[...]}, {"type":"step","step":id,
// "state":"started|done|skipped"}, {"type":"progress","step":id,"done":n,"total":n}, {"type":"error","id":code},
// {"type":"end","result":"ok|..."}.
std::unique_ptr<ISetupProtocolParser> MakeSetupProtocolParser(SetupProtocol protocol);

} // namespace infinity::core::games
