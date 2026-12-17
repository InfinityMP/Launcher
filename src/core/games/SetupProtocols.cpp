#include <algorithm>
#include <charconv>
#include <string>

#include "core/games/SetupEvents.h"

namespace infinity::core::games {

namespace {

using Kind = SetupEvent::Kind;

// The first word of line, and the rest after one space (both views into line).
std::pair<std::string_view, std::string_view> Split(std::string_view line) {
    const auto space = line.find(' ');
    if (space == std::string_view::npos) return {line, {}};
    return {line.substr(0, space), line.substr(space + 1)};
}

std::string_view Trim(std::string_view s) {
    while (!s.empty() && (s.back() == '\r' || s.back() == '\n' || s.back() == ' ' || s.back() == '\t')) s.remove_suffix(1);
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t')) s.remove_prefix(1);
    return s;
}

bool ToNumber(std::string_view s, double *out) {
    const auto r = std::from_chars(s.data(), s.data() + s.size(), *out);
    return r.ec == std::errc{} && r.ptr == s.data() + s.size();
}

SetupEvent Make(Kind kind, std::string step = {}, std::string label = {}) {
    SetupEvent e;
    e.kind = kind;
    e.step = std::move(step);
    e.label = std::move(label);
    return e;
}

// Recomp Launcher's prepare protocol (its docs/DEVELOPERS.md): every other line is log. Success is exit code 0; the
// process runner says Done, not a line.
class RecompLauncherParser final : public ISetupProtocolParser {
  public:
    std::optional<SetupEvent> Parse(std::string_view raw) override {
        const auto [word, rest] = Split(Trim(raw));
        if (word == "progress") {
            const auto [value, text] = Split(rest);
            double f = 0;
            if (!ToNumber(value, &f)) return std::nullopt;
            SetupEvent e = Make(Kind::Progress, {}, std::string(text));
            e.fraction = std::clamp(f, 0.0, 1.0);
            e.whole = true;
            return e;
        }
        if (word == "wrong-input") {
            const auto [id, reason] = Split(rest);
            SetupEvent e = Make(Kind::Error, std::string(id), std::string(reason));
            e.code = "wrong-input";
            return e;
        }
        return std::nullopt;
    }
};

// SpaceAnimalsRecomp: recomp/launcher/preparer.py (its words are French: étape = step, progrès, sauté = skipped,
// fini = finished, erreur).
class StarFoxLinesParser final : public ISetupProtocolParser {
  public:
    std::optional<SetupEvent> Parse(std::string_view raw) override {
        const std::string_view line = Trim(raw);
        if (line.empty() || line.front() != '@') return std::nullopt;
        const auto [word, rest] = Split(line.substr(1));
        if (word == "etapes") {
            SetupEvent e = Make(Kind::Steps);
            e.count = rest.empty() ? 0 : 1;
            for (const char c : rest) e.count += c == ',';
            e.label = std::string(rest);
            return e;
        }
        if (word == "etape" && !rest.empty()) return Make(Kind::Step, std::string(rest));
        if (word == "saute" && !rest.empty()) return Make(Kind::Skip, std::string(rest));
        if (word == "info") return Make(Kind::Info, {}, std::string(rest));
        if (word == "fini") return Make(Kind::Done);
        if (word == "progres") {
            double f = 0;
            if (!ToNumber(rest, &f)) return std::nullopt;
            SetupEvent e = Make(Kind::Progress);
            e.fraction = std::clamp(f, 0.0, 1.0);
            return e;
        }
        if (word == "erreur") {
            SetupEvent e = Make(Kind::Error, {}, std::string(rest));
            e.code = "failed";
            return e;
        }
        return std::nullopt; // @ok, @rapport...: nothing for the progress bar
    }
};

} // namespace

std::unique_ptr<ISetupProtocolParser> MakeSetupProtocolParser(SetupProtocol protocol) {
    switch (protocol) {
    case SetupProtocol::RecompLauncher: return std::make_unique<RecompLauncherParser>();
    case SetupProtocol::StarFoxLines: return std::make_unique<StarFoxLinesParser>();
    }
    return nullptr;
}

} // namespace infinity::core::games
