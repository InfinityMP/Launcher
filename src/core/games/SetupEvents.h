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
        Error,     // failed: code (the recomp's error code, "wrong-input" with step = the input) and label (detail)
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

// RecompLauncher: Recomp Launcher's prepare protocol, which mkw-recomp (--recomplauncher) and mtf-recompiled (--prepare)
// speak: "progress <0..1> <text>" (the whole setup) and "wrong-input <id> <reason>" (the copy is not the right one).
// SPR Recomp's setup is run the same way and says it in JSON lines instead; both are read.
// StarFoxLines: SpaceAnimalsRecomp's preparer.py: "@etapes a,b,c", "@etape <id>", "@progres <0..1>", "@info <text>",
// "@ok <id>", "@saute <id>", "@fini <seconds>", "@erreur <text>".
std::unique_ptr<ISetupProtocolParser> MakeSetupProtocolParser(SetupProtocol protocol);

} // namespace infinity::core::games
