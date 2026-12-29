#include <algorithm>
#include <charconv>
#include <string>

#include "core/games/JsonRead.h"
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

// SPR Recomp's setup (its installer/events.py) says everything as one JSON object a line, whoever started it: "start" with the
// ids of its steps, "step", "progress" within a step, "error" with an id and params, and an "end" that only says "failed".
class JsonLinesReader {
  public:
    std::optional<SetupEvent> Parse(std::string_view line) {
        const json::Doc doc(line);
        yyjson_val *root = doc.Root();
        const std::string type = json::Str(root, "type");
        if (type == "start") {
            SetupEvent e = Make(Kind::Steps);
            e.count = static_cast<int>(json::Strings(root, "steps").size());
            return e.count ? std::optional(e) : std::nullopt;
        }
        if (type == "step") {
            const std::string state = json::Str(root, "state");
            if (state != "started" && state != "skipped") return std::nullopt; // "done": the next one starts, or the end comes
            furthest_ = 0;
            return Make(state == "started" ? Kind::Step : Kind::Skip, OurName(json::Str(root, "step")));
        }
        if (type == "progress") {
            const double done = json::Num(root, "done"), total = json::Num(root, "total");
            if (total <= 0) return std::nullopt;
            furthest_ = std::max(furthest_, std::clamp(done / total, 0.0, 1.0)); // a step's phases each count from 0: never back
            SetupEvent e = Make(Kind::Progress);
            e.fraction = furthest_;
            return e;
        }
        if (type == "error") {
            std::string said = json::Str(root, "message");
            if (said.empty()) {
                said = json::Str(root, "id");
                std::string with;
                for (const auto &[name, value] : json::Map(root, "params")) with += (with.empty() ? "" : ", ") + name + ": " + value;
                if (!with.empty()) said += " (" + with + ")";
            }
            SetupEvent e = Make(Kind::Error, {}, std::move(said));
            e.code = "failed";
            return e;
        }
        return std::nullopt;
    }

  private:
    // Its steps by the names the launcher has words for ("setup.step."); "" for one it has none for.
    static std::string OurName(std::string_view step) {
        static constexpr std::pair<std::string_view, std::string_view> kNames[] = {
            {"check", "check"},     {"extract", "romfs"},   {"dkb_data", "romfs"},      {"dkb_translator", "shaders"}, {"lift", "generate"},
            {"compile", "compile"}, {"prepare", "shaders"}, {"dkb_shaders", "shaders"}, {"dkb_verify", "check"},       {"cleanup", "cleanup"}};
        for (const auto &[theirs, ours] : kNames)
            if (theirs == step) return std::string(ours);
        return {};
    }

    double furthest_ = 0; // of the step it is at
};

// Recomp Launcher's prepare protocol (its docs/DEVELOPERS.md): every other line is log. Success is exit code 0; the
// process runner says Done, not a line.
class RecompLauncherParser final : public ISetupProtocolParser {
  public:
    std::optional<SetupEvent> Parse(std::string_view raw) override {
        const std::string_view line = Trim(raw);
        if (line.starts_with('{')) return json_.Parse(line);
        const auto [word, rest] = Split(line);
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

  private:
    JsonLinesReader json_;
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

// mkw-recomp's prepare.py without --recomplauncher (tools/prepare/machine.py emit): one event a line, every other line
// log. Its error codes about the copy (nogame, encrypted, version, romfs, moved, source) are the copy's fault.
class StepsParser final : public ISetupProtocolParser {
  public:
    std::optional<SetupEvent> Parse(std::string_view raw) override {
        const auto [word, rest] = Split(Trim(raw));
        if (word == "step" && !rest.empty()) return Make(Kind::Step, std::string(rest));
        if (word == "skip" && !rest.empty()) return Make(Kind::Skip, std::string(rest));
        if (word == "done" && rest.empty()) return Make(Kind::Done);
        if (word == "progress") {
            const auto [done, total] = Split(rest);
            double d = 0, t = 0;
            if (!ToNumber(done, &d) || !ToNumber(total, &t) || t <= 0) return std::nullopt;
            SetupEvent e = Make(Kind::Progress);
            e.fraction = std::clamp(d / t, 0.0, 1.0);
            return e;
        }
        if (word == "error") {
            const auto [code, detail] = Split(rest);
            static constexpr std::string_view kCopy[] = {"nogame", "encrypted", "version", "romfs", "moved", "source"};
            const bool copy = std::find(std::begin(kCopy), std::end(kCopy), code) != std::end(kCopy);
            SetupEvent e = Make(Kind::Error, std::string(code), std::string(detail));
            e.code = copy ? "wrong-input" : "failed";
            return e;
        }
        return std::nullopt;
    }
};

// Metroid Dread's dread_setup.py: "@@P <percent> <stage>|<detail>", "@@E <message>", "@@D"; every other line is log.
class PercentLinesParser final : public ISetupProtocolParser {
  public:
    std::optional<SetupEvent> Parse(std::string_view raw) override {
        const std::string_view line = Trim(raw);
        if (!line.starts_with("@@")) return std::nullopt;
        const auto [word, rest] = Split(line.substr(2));
        if (word == "D") return Make(Kind::Done);
        if (word == "E") {
            SetupEvent e = Make(Kind::Error, {}, std::string(rest));
            e.code = "failed";
            return e;
        }
        if (word == "P") {
            const auto [value, text] = Split(rest);
            double percent = 0;
            if (!ToNumber(value, &percent)) return std::nullopt;
            const size_t bar = text.find('|');
            SetupEvent e = Make(Kind::Progress, {}, std::string(text.substr(0, bar)));
            e.fraction = std::clamp(percent / 100.0, 0.0, 1.0);
            e.whole = true;
            return e;
        }
        return std::nullopt;
    }
};

} // namespace

std::unique_ptr<ISetupProtocolParser> MakeSetupProtocolParser(SetupProtocol protocol) {
    switch (protocol) {
    case SetupProtocol::RecompLauncher: return std::make_unique<RecompLauncherParser>();
    case SetupProtocol::StarFoxLines: return std::make_unique<StarFoxLinesParser>();
    case SetupProtocol::Steps: return std::make_unique<StepsParser>();
    case SetupProtocol::PercentLines: return std::make_unique<PercentLinesParser>();
    }
    return nullptr;
}

} // namespace infinity::core::games
