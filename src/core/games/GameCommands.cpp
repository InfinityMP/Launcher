#include "core/games/GameCommands.h"

#include <algorithm>
#include <cctype>
#include <system_error>

#include "core/games/Placeholders.h"
#include "core/games/PlayerFiles.h"
#include "core/games/RecompSupport.h"
#include "core/platform/Paths.h"
#include "core/system/FileTree.h"

namespace infinity::core::games {

namespace fs = std::filesystem;
using system::ProcessSpec;

namespace {

// The first candidate that exists, relative to {install}.
std::optional<fs::path> FindProgram(const Placeholders &places, const std::vector<std::string> &candidates) {
    std::error_code ec;
    for (const std::string &c : candidates) {
        const fs::path p = places.Path(c);
        if (fs::is_regular_file(p, ec)) return p;
    }
    return std::nullopt;
}

// A program of this OS's own may be run: a recomp's AppImage the player's browser downloaded, or a program a zip made
// on Windows brought without its Unix modes, has no execute bit (a Windows build through Proton needs none).
void RunnableHere(const fs::path &program) {
    std::string ext = platform::ToUtf8(program.extension());
    std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (ext != ".exe" && ext != ".bat" && ext != ".cmd") platform::MakeExecutable(program);
}

// One of a game of the player's own that names a file they did not give: left out, as Recomp Launcher does.
bool NamesMissingFile(const InstallFacts &facts, const std::string &text) {
    if (!facts.game->infinity.own) return false;
    const std::vector<std::string> named = InputsNamed(text);
    return std::any_of(named.begin(), named.end(), [&](const std::string &id) { return !facts.given.contains(id); });
}

void RecompLauncherEnvironment(ProcessSpec &spec, const InstallFacts &facts, const Placeholders &places, const LaunchContext &context) {
    const bool own = facts.game->infinity.own;
    if (own && !facts.game->infinity.guided) return; // as from its own folder: one told of a launcher may look for its saves elsewhere
    std::error_code ec;
    if (facts.game->UsesData() && MissingData(facts).empty()) fs::create_directories(places.Data(), ec);
    // the recomp's own record would win over RECOMPLAUNCHER_DATA: only against it, since some let the player choose no
    // other folder in the game while their variable is set
    if (const std::string &name = facts.game->infinity.data_env; !name.empty() && !facts.recorded_data.empty() && !system::SamePath(places.Data(), facts.recorded_data))
        spec.env[name] = platform::ToUtf8(places.Data());
    spec.env["RECOMPLAUNCHER"] = "1";
    spec.env["RECOMPLAUNCHER_DATA"] = platform::ToUtf8(places.Data());
    spec.env["RECOMPLAUNCHER_MODE"] = context.big_picture ? "bigpicture" : "desktop";
    if (!context.pad.empty()) spec.env["RECOMPLAUNCHER_PAD"] = context.pad;
    if (own) return; // what follows is the network's
    spec.env["INFINITY_LAUNCHER"] = "1";
    for (const auto &[k, v] : context.env) spec.env[k] = v;
}

} // namespace

std::optional<ProcessSpec> BuildPrepareCommand(const InstallFacts &facts, const fs::path &copy, const InputPaths &others, int jobs,
                                               bool in_place, std::string *error, const SetupChoices &choices) {
    const InPlaceSetup *variant = in_place && facts.game->infinity.in_place ? &*facts.game->infinity.in_place : nullptr;
    const RecompManifest &manifest = facts.Manifest();
    if (!manifest.prepare) {
        if (error) *error = "this recomp has no setup";
        return std::nullopt;
    }
    Placeholders places = facts.Places();
    places.Set("jobs", std::to_string(jobs));
    places.Set("version", choices.version);
    if (!copy.empty()) places.Input("game", copy);
    for (const auto &[id, path] : others)
        if (!path.empty()) places.Input(id, path);
    // the file an input names, if the player gave it
    auto given = [&](const std::string &id) { return id == "game" ? !copy.empty() : others.contains(id) && !others.at(id).empty(); };
    // an in-place setup's own program when the install has it (lead_args first), else the manifest's
    std::optional<fs::path> program;
    bool own = false;
    if (variant && !variant->program.empty()) own = (program = FindProgram(places, variant->program)).has_value();
    if (!own) program = FindProgram(places, manifest.prepare->program);
    if (!program) {
        if (error) *error = "the setup program is missing from " + platform::ToUtf8(facts.install);
        return std::nullopt;
    }
    RunnableHere(*program);
    ProcessSpec spec;
    spec.program = platform::ToUtf8(*program);
    if (own)
        for (const std::string &arg : variant->lead_args) spec.args.push_back(places.Expand(arg));
    for (const std::string &arg : manifest.prepare->args) {
        if (variant && std::find(variant->drop_args.begin(), variant->drop_args.end(), arg) != variant->drop_args.end()) continue;
        // an input not given: a rebuild with the copy kept leaves out what names the inputs (as Recomp Launcher does),
        // an optional one is left out, any other cannot be done without
        bool skip = false;
        for (size_t at = arg.find("{input:"); at != std::string::npos && !skip; at = arg.find("{input:", at + 1)) {
            const size_t end = arg.find('}', at);
            if (end == std::string::npos) break;
            const std::string id = arg.substr(at + 7, end - at - 7);
            if (given(id)) continue;
            const ManifestInput *input = manifest.Input(id);
            if (copy.empty() && manifest.prepare->keeps_copy) skip = true;
            else if (input && input->optional) skip = true;
            else {
                if (error) *error = copy.empty() || id == "game" ? "the setup needs your copy of the game" : "the setup needs " + (input && !input->label.empty() ? input->label : id);
                return std::nullopt;
            }
        }
        if (!skip) spec.args.push_back(places.Expand(arg));
    }
    for (const std::string &arg : choices.option_args) spec.args.push_back(places.Expand(arg));
    for (const std::string &arg : facts.game->infinity.prepare_args) spec.args.push_back(places.Expand(arg));
    if (variant)
        for (const std::string &arg : variant->prepare_args) spec.args.push_back(places.Expand(arg));
    for (const auto &[k, v] : manifest.prepare->env) spec.env[k] = places.Expand(v);
    for (const auto &[k, v] : facts.game->infinity.prepare_env) // a version not known: what the install's own manifest says stays
        if (!choices.version.empty() || v.find("{version}") == std::string::npos) spec.env[k] = places.Expand(v);
    if (own)
        for (const auto &[k, v] : variant->env) spec.env[k] = places.Expand(v);
    RecompLauncherEnvironment(spec, facts, places, {});
    // the setup's own temporary folder, as Recomp Launcher gives it
    const fs::path temp = facts.install / ".recomplauncher-tmp";
    std::error_code ec;
    fs::create_directories(temp, ec);
    for (const char *name : {"TMP", "TEMP", "TMPDIR"}) spec.env[name] = platform::ToUtf8(temp);
    spec.cwd = platform::ToUtf8(facts.install);
    spec.capture_output = true;
    spec.new_console = true;
    return spec;
}

std::optional<ProcessSpec> BuildStartCommand(const InstallFacts &facts, const LaunchContext &context, std::string *error) {
    const RecompManifest &manifest = facts.Manifest();
    const Placeholders places = facts.Places();
    const fs::path front_end = context.front_end ? facts.FrontEndProgram() : fs::path();
    const fs::path program = front_end.empty() ? facts.Program() : front_end; // the player's own, or the manifest's
    std::error_code ec;
    if (!fs::is_regular_file(program, ec)) {
        if (error) *error = "the game's program is missing: " + platform::ToUtf8(program.empty() ? facts.install : program);
        return std::nullopt;
    }
    RunnableHere(program);
    ProcessSpec spec;
    spec.program = platform::ToUtf8(program);
    const auto &direct = facts.game->infinity.play;
    if (!front_end.empty()) { // another program, the recomp's own launcher: it starts the game itself
        spec.args = places.Expand(facts.game->infinity.front_end.args);
        for (const auto &[k, v] : facts.game->infinity.front_end.env) spec.env[k] = places.Expand(v);
        RecompLauncherEnvironment(spec, facts, places, context);
        spec.cwd = platform::ToUtf8(program.parent_path());
        return spec;
    }
    spec.args = places.Expand(context.front_end ? facts.game->infinity.front_end.args : direct.args);
    for (const std::string &arg : manifest.start.args)
        if (!NamesMissingFile(facts, arg)) spec.args.push_back(places.Expand(arg));
    // its own front end reads its own list of mods; another author's mod may not be there (not approved, or taken back)
    if (const auto &mod = facts.game->infinity.mod; context.with_mod && !context.front_end && mod && (facts.mod_installed || OwnMod(*mod)))
        for (const std::string &arg : mod->launch_args) spec.args.push_back(places.Expand(arg));
    for (const auto &[k, v] : manifest.start.env)
        if (!NamesMissingFile(facts, v)) spec.env[k] = places.Expand(v);
    for (const auto &[k, v] : direct.env) {
        if (!context.front_end) {
            spec.env[k] = places.Expand(v);
            continue;
        }
        spec.env.erase(k); // its own front end: what would skip it is gone
        if (!facts.game->infinity.front_end.env.contains(k)) spec.unset_env.push_back(k);
    }
    if (context.front_end)
        for (const auto &[k, v] : facts.game->infinity.front_end.env) spec.env[k] = places.Expand(v);
    if (const auto &rooms = facts.game->infinity.rooms; rooms && !context.room.empty()) {
        const Placeholders room = Placeholders(places).Set("room", context.room);
        for (const auto &[k, v] : rooms->join) spec.env[k] = room.Expand(v);
    }
    if (context.meet != LaunchContext::Meet::Server) {
        const bool host = context.meet == LaunchContext::Meet::Host;
        const Connect connect = facts.game->infinity.connect.value_or(Connect{});
        const std::optional<Connect::Way> &way = host ? connect.host : connect.join;
        if (!way || (!host && (context.address.empty() || ConnectAddress(context.address) != context.address))) {
            if (error) *error = host ? "the game cannot host" : "the game cannot join there";
            return std::nullopt;
        }
        const Placeholders met = Placeholders(places).Set("address", context.address);
        for (const std::string &arg : way->args) spec.args.push_back(met.Expand(arg));
        for (const auto &[k, v] : way->env) spec.env[k] = met.Expand(v);
    }
    RecompLauncherEnvironment(spec, facts, places, context);
    const std::string &start_in = facts.game->infinity.start_in; // a recomp reads its files beside its program, or says where
    spec.cwd = platform::ToUtf8(start_in.empty() ? program.parent_path() : places.Path(start_in));
    return spec;
}

std::string ConnectAddress(std::string_view typed) {
    std::string out;
    for (const char c : typed) {
        if (c == ' ' || c == '\t' || c == '\r' || c == '\n') continue;
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        if (!plain && std::string_view(".:-_[]").find(c) == std::string_view::npos) return {};
        out += c;
    }
    return out.size() > 100 || out.starts_with('-') ? std::string() : out;
}

std::vector<TaskHere> TasksHere(const InstallFacts &facts) {
    std::vector<TaskHere> out;
    if (!facts.game || !facts.installed) return out;
    const Placeholders places = facts.Places();
    for (const GameTask &task : facts.game->infinity.tasks) {
        for (const std::string &candidate : task.program) {
            const fs::path program = places.Path(candidate);
            std::string ext = platform::ToUtf8(program.extension());
            std::transform(ext.begin(), ext.end(), ext.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
#ifdef _WIN32
            const bool ours = ext == ".exe";
#else
            const bool ours = ext != ".exe";
#endif
            std::error_code ec;
            if (!ours || !fs::is_regular_file(program, ec)) continue;
            out.push_back({&task, program});
            break;
        }
    }
    return out;
}

std::optional<ProcessSpec> BuildTaskCommand(const InstallFacts &facts, std::string_view id, std::string_view choice, const fs::path &file, std::string *error) {
    const auto no = [&](const char *why) {
        if (error) *error = why;
        return std::nullopt;
    };
    const std::vector<TaskHere> tasks = TasksHere(facts);
    const auto here = std::find_if(tasks.begin(), tasks.end(), [&](const TaskHere &t) { return t.task->id == id; });
    if (here == tasks.end()) return no("its program is missing");
    const GameTask &task = *here->task;
    const auto way = std::find_if(task.choices.begin(), task.choices.end(), [&](const GameTask::Choice &c) { return c.id == choice; });
    if (way == task.choices.end() && (!task.choices.empty() || !choice.empty())) return no("there is no such choice");
    const bool asks = way != task.choices.end() && way->file;
    std::error_code ec;
    if (asks && !fs::is_regular_file(file, ec)) return no("the file is not there");
    RunnableHere(here->program);
    const Placeholders places = facts.Places();
    ProcessSpec spec;
    spec.program = platform::ToUtf8(here->program);
    spec.args = places.Expand(task.args);
    if (way != task.choices.end())
        for (const std::string &arg : way->args) {
            std::string said = places.Expand(arg); // before the file's own name, which is nobody's to expand
            if (const size_t at = said.find("{file}"); asks && at != std::string::npos) said.replace(at, 6, platform::ToUtf8(file));
            spec.args.push_back(std::move(said));
        }
    for (const auto &[k, v] : task.env) spec.env[k] = places.Expand(v);
    RecompLauncherEnvironment(spec, facts, places, {});
    spec.cwd = platform::ToUtf8(facts.install);
    spec.capture_output = true;
    spec.new_console = true;
    return spec;
}

std::string RoomProblem(const InstallFacts &facts, const std::string &version, bool full) {
    if (!facts.installed || !facts.set_up) return "setup";
    const InfinityProfile &game = facts.game->infinity;
    if (version != (game.sdk != Sdk::None && game.mod ? facts.mod_version : facts.version)) return "version"; // a room is for one release
    return full ? "full" : "";
}

std::optional<ProcessSpec> BuildBeforeStartCommand(const InstallFacts &facts, const LaunchContext &context) {
    if (facts.game->infinity.before_start_args.empty()) return std::nullopt;
    auto spec = BuildStartCommand(facts, context, nullptr);
    if (!spec) return std::nullopt;
    spec->args = facts.game->infinity.before_start_args;
    spec->capture_output = true;
    spec->new_console = true;
    return spec;
}

std::string ExitMessage(const InstallFacts &facts, int code) {
    const auto &codes = facts.Manifest().exit_codes;
    const auto it = codes.find(std::to_string(code));
    if (it == codes.end() || it->second == "ok" || it->second == "setup") return {};
    return it->second;
}

bool IsNormalExit(const InstallFacts &facts, int code) {
    if (code == 0) return true;
    const auto &codes = facts.Manifest().exit_codes;
    const auto it = codes.find(std::to_string(code));
    return it != codes.end() && (it->second == "ok" || it->second == "setup");
}

bool WantsSetup(const InstallFacts &facts, int code) {
    const auto &codes = facts.Manifest().exit_codes;
    const auto it = codes.find(std::to_string(code));
    return code != 0 && it != codes.end() && it->second == "setup";
}

} // namespace infinity::core::games
