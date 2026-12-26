// infinity-updater: installs a launcher update the launcher handed over (data/updates/job.json), in a window that
// shows each stage, then starts the launcher again. It runs from a copy in the data folder, so the files it replaces
// (its own too) are free.
//
//   infinity-updater --job <job.json>
//   infinity-updater --demo <waiting|unpacking|replacing|post-install|starting|done|failed> [--shot file.png] [--shot-frame N]
#include <SDL3/SDL_main.h>

#include <cstdio>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <system_error>
#include <vector>

#include "app/Appearance.h"
#include "app/EmbeddedData.h"
#include "app/Localization.h"
#include "core/log/Log.h"
#include "core/platform/Candidate.h"
#include "core/platform/Paths.h"
#include "core/settings/Settings.h"
#include "core/update/Releases.h"
#include "core/update/UpdateInstall.h"
#include "ui/host/SdlHost.h"
#include "ui/host/SdlInput.h"
#include "updater/UpdaterView.h"

namespace {

namespace fs = std::filesystem;
namespace log = infinity::core::log;
namespace update = infinity::core::update;
using Stage = update::InstallProgress::Stage;

struct Options {
    fs::path job, shot;
    std::string demo;
    int shot_frame = 30;
};

std::optional<Options> Parse(const std::vector<std::string> &args) {
    Options o;
    for (size_t i = 0; i < args.size(); ++i) {
        const bool more = i + 1 < args.size();
        if (args[i] == "--job" && more) o.job = infinity::core::platform::FromUtf8(args[++i]);
        else if (args[i] == "--demo" && more) o.demo = args[++i];
        else if (args[i] == "--shot" && more) o.shot = infinity::core::platform::FromUtf8(args[++i]);
        else if (args[i] == "--shot-frame" && more) o.shot_frame = std::atoi(args[++i].c_str());
        else return std::nullopt;
    }
    if (o.job.empty() == o.demo.empty()) return std::nullopt;
    return o;
}

// A made-up progress for --demo (screenshots of each stage).
update::InstallProgress Demo(const std::string &stage) {
    update::InstallProgress p;
    p.progress = 0.42;
    if (stage == "waiting") p.stage = Stage::Waiting, p.progress = -1;
    else if (stage == "unpacking") p.stage = Stage::Unpacking;
    else if (stage == "replacing") p.stage = Stage::Replacing, p.detail = "infinity-launcher.exe";
    else if (stage == "post-install") p.stage = Stage::PostInstall, p.detail = "move {data}/cache/old -> {data}/cache/new";
    else if (stage == "starting") p.stage = Stage::Starting, p.progress = -1;
    else if (stage == "done") p.stage = Stage::Done;
    else {
        p.stage = Stage::Failed, p.failed_at = Stage::PostInstall, p.rolled_back = true;
        p.error = "move {data}/cache/old -> {data}/cache/new: something is already there";
    }
    return p;
}

void SetUpLogging(const fs::path &data) {
    auto sinks = std::make_shared<log::FanOutSink>();
    sinks->Add(std::make_shared<log::ConsoleSink>());
    if (!data.empty()) {
        auto file = std::make_shared<log::FileSink>(data / "logs" / "updater.log");
        if (file->IsOpen()) sinks->Add(std::move(file));
    }
    log::SetSink(std::move(sinks));
}

} // namespace

int main(int argc, char *argv[]) {
    infinity::core::platform::UseCandidate(update::StageOf(INFINITY_VERSION) != update::Stage::Final);
    const std::vector<std::string> args(argv + 1, argv + argc);
    const auto options = Parse(args);
    if (!options) {
        std::fputs("usage: infinity-updater --job <job.json>\n       infinity-updater --demo <stage> [--shot file.png] [--shot-frame N]\n", stderr);
        return 2;
    }

    // the job, as the launcher wrote it
    std::optional<update::UpdateJob> job;
    std::string error;
    if (!options->job.empty()) {
        std::ifstream in(options->job, std::ios::binary);
        std::stringstream text;
        text << in.rdbuf();
        job = update::ReadUpdateJob(text.str(), &error);
    }
    const fs::path data = job ? job->roots.data : infinity::core::platform::LauncherDataDir();
    SetUpLogging(data);
    if (!options->job.empty() && !job) {
        log::Error("updater: {} ({})", error, infinity::core::platform::ToUtf8(options->job));
        return 1;
    }

    // the launcher's own language and light or dark, from its settings
    infinity::core::settings::JsonSettingsFile settings(data / "settings.json");
    infinity::app::Localization localization(settings);
    infinity::app::Appearance appearance(settings);

    infinity::ui::SdlHost host;
    infinity::ui::HostOptions host_options;
    host_options.title = "Infinity Updater";
    host_options.width = 1000, host_options.height = 640;
    host_options.hidden = !options->shot.empty();
    host_options.icon = infinity::app::EmbeddedUpdaterIcon();
    if (!host.Open(host_options)) {
        log::Error("updater: {}", host.Error());
        return 1;
    }
    infinity::ui::SdlInput input;
    kit::Ui ui;
    ui.theme = kit::Theme(appearance.Dark() ? kit::Scheme::Dark : kit::Scheme::Light, kit::Contrast::Normal);
    const auto &text = localization.Text();
    ui.strings.ok = std::string(text.Get("hint.select"));
    ui.strings.back = std::string(text.Get("hint.back"));
    host.SetFontFallbacks(localization.Fonts());

    update::NativeInstallHost install_host;
    std::unique_ptr<update::UpdateInstaller> installer;
    if (job) {
        installer = std::make_unique<update::UpdateInstaller>(*job, install_host);
        installer->Start();
    }
    infinity::updater::UpdaterView view(text);
    const std::string from = job ? job->from_version : "0.1.0", to = job ? job->version : "0.2.0";

    int code = 0;
    uint64_t done_at = 0;
    for (int frame = 1;; ++frame) {
        bool quit = false;
        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            if (e.type == SDL_EVENT_QUIT) quit = true;
            if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED) input.RefreshPads();
            host.ToRenderCoordinates(&e);
            input.Event(e);
        }
        const update::InstallProgress p = installer ? installer->Snapshot() : Demo(options->demo);
        // closing the window while it works would leave the files half done: only once it ended
        const bool working = installer && p.stage != Stage::Done && p.stage != Stage::Failed;
        if (quit && !working) break;

        kit::Input in = input.Take(false);
        ui.SetPadFamily(input.Family(), input.Layout());
        float pw = 0, ph = 0;
        ImDrawList *dl = host.BeginFrame(ui, in.now_ms, &pw, &ph);
        ui.BeginFrame(dl, pw, ph, in);
        const infinity::updater::UpdaterAction action = view.Frame(ui, p, from, to);
        ui.EndFrame();
        host.EndFrame(ui);
        if (!options->shot.empty() && frame == options->shot_frame) {
            host.SaveScreenshot(options->shot);
            break;
        }
        host.Present();

        if (action == infinity::updater::UpdaterAction::StartLauncher && installer) {
            if (!installer->StartLauncher(&error)) log::Error("updater: the launcher could not be started: {}", error);
            break;
        }
        if (action == infinity::updater::UpdaterAction::Close) {
            code = 1;
            break;
        }
        if (installer && p.stage == Stage::Done) { // a moment to read it, then gone
            if (!done_at) done_at = in.now_ms;
            if (in.now_ms - done_at > (job->relaunch ? 900u : 2000u)) break;
        }
        if (installer && p.stage == Stage::Failed) code = 1;
    }
    if (installer && installer->Snapshot().stage == Stage::Done) {
        std::error_code ec;
        fs::remove(options->job, ec); // its work is done
    }
    log::Info("updater: ends ({})", code);
    return code;
}
