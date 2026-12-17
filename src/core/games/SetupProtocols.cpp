#include <algorithm>
#include <charconv>
#include <string>

#include <yyjson.h>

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

template <typename T> bool ToNumber(std::string_view s, T *out) {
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

// mkw-recomp: tools/prepare/prepare.py (plain mode: the start screen's own events).
class MkwLinesParser final : public ISetupProtocolParser {
  public:
    std::optional<SetupEvent> Parse(std::string_view raw) override {
        const auto [word, rest] = Split(Trim(raw));
        if (word == "step" && !rest.empty()) return Make(Kind::Step, std::string(rest));
        if (word == "skip" && !rest.empty()) return Make(Kind::Skip, std::string(rest));
        if (word == "done" && rest.empty()) return Make(Kind::Done);
        if (word == "progress") {
            const auto [done_text, total_text] = Split(rest);
            uint64_t done = 0, total = 0;
            if (!ToNumber(done_text, &done) || !ToNumber(total_text, &total)) return std::nullopt;
            SetupEvent e = Make(Kind::Progress);
            e.fraction = total ? std::min(1.0, static_cast<double>(done) / static_cast<double>(total)) : 0.0;
            return e;
        }
        if (word == "error") {
            const auto [code, detail] = Split(rest);
            SetupEvent e = Make(Kind::Error, {}, std::string(detail));
            e.code = code.empty() ? "failed" : std::string(code);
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

std::string Str(yyjson_val *obj, const char *key) {
    const char *s = yyjson_get_str(yyjson_obj_get(obj, key));
    return s ? s : "";
}

// mtf-recompiled: installer/events.py (the CLI's JSON event stream).
class MtfJsonParser final : public ISetupProtocolParser {
  public:
    std::optional<SetupEvent> Parse(std::string_view raw) override {
        const std::string_view line = Trim(raw);
        if (line.empty() || line.front() != '{') return std::nullopt;
        yyjson_doc *doc = yyjson_read(line.data(), line.size(), 0);
        if (!doc) return std::nullopt;
        std::optional<SetupEvent> out = Read(yyjson_doc_get_root(doc));
        yyjson_doc_free(doc);
        return out;
    }

  private:
    static std::optional<SetupEvent> Read(yyjson_val *root) {
        if (!yyjson_is_obj(root)) return std::nullopt;
        const std::string type = Str(root, "type");
        if (type == "start") {
            SetupEvent e = Make(Kind::Steps);
            e.count = static_cast<int>(yyjson_arr_size(yyjson_obj_get(root, "steps")));
            return e;
        }
        if (type == "step") {
            const std::string state = Str(root, "state");
            if (state == "started") return Make(Kind::Step, Str(root, "step"));
            if (state == "skipped") return Make(Kind::Skip, Str(root, "step"));
            return std::nullopt;
        }
        if (type == "progress") {
            yyjson_val *done = yyjson_obj_get(root, "done"), *total = yyjson_obj_get(root, "total");
            if (!yyjson_is_num(done) || !yyjson_is_num(total)) return std::nullopt;
            const double t = yyjson_get_num(total);
            SetupEvent e = Make(Kind::Progress, Str(root, "step"), Str(root, "phase"));
            e.fraction = t > 0 ? std::clamp(yyjson_get_num(done) / t, 0.0, 1.0) : 0.0;
            return e;
        }
        if (type == "error") {
            SetupEvent e = Make(Kind::Error, Str(root, "step"));
            e.code = Str(root, "id");
            if (e.code.empty()) e.code = "failed";
            return e;
        }
        if (type == "end") {
            const std::string result = Str(root, "result");
            if (result == "ok" || result == "done" || result == "up_to_date") return Make(Kind::Done);
            SetupEvent e = Make(Kind::Error);
            e.code = result.empty() ? "failed" : result;
            return e;
        }
        return std::nullopt;
    }
};

} // namespace

std::unique_ptr<ISetupProtocolParser> MakeSetupProtocolParser(SetupProtocol protocol) {
    switch (protocol) {
    case SetupProtocol::MkwLines: return std::make_unique<MkwLinesParser>();
    case SetupProtocol::StarFoxLines: return std::make_unique<StarFoxLinesParser>();
    case SetupProtocol::MtfJson: return std::make_unique<MtfJsonParser>();
    }
    return nullptr;
}

} // namespace infinity::core::games
