#include "app/Application.h"

#include "app/EmbeddedArt.h"
#include "app/EmbeddedData.h"
#include "core/system/HttpDownloader.h"
#include "core/system/NativeProcessLauncher.h"
#include "core/system/Runners.h"
#include "core/identity/NplnIdentity.h"
#include "core/log/Log.h"
#include "core/platform/Paths.h"
#include "ui/pages/AddGamePage.h"
#include "ui/pages/GalleryPage.h"
#include "ui/pages/GamePage.h"
#include "ui/pages/GameSettingsPage.h"
#include "ui/pages/HomePage.h"
#include "ui/pages/SignInPage.h"

namespace infinity::app {

namespace log = core::log;

Application::Application(Options options) : options_(std::move(options)) {
    text_ = std::make_shared<core::i18n::LangCatalog>(core::i18n::LangCatalog::Parse(EmbeddedEnglishText()));
    // INFINITY_IDENTITY points the launcher at another Identity Provider (a test server)
    const auto override_origin = core::platform::EnvPath("INFINITY_IDENTITY").string();
    identity_ = std::make_unique<core::identity::NplnIdentityApi>(override_origin.empty() ? core::identity::kInfinityIdentity : override_origin);
    // INFINITY_ACCOUNTS_DIR keeps the account store elsewhere (tests, screenshots): never the player's own sign-in
    accounts_ = std::make_unique<core::identity::SharedAccountStore>(core::platform::EnvPath("INFINITY_ACCOUNTS_DIR").string());
    signin_ = std::make_unique<core::identity::SignInService>(*identity_, *accounts_, "Infinity Launcher");

    // INFINITY_DATA_DIR and INFINITY_RECOMPLAUNCHER_DIR point elsewhere (tests, screenshots): never the player's own
    std::filesystem::path data_dir = core::platform::EnvPath("INFINITY_DATA_DIR");
    if (data_dir.empty()) data_dir = core::platform::LauncherDataDir();
    std::filesystem::path rl_dir = core::platform::EnvPath("INFINITY_RECOMPLAUNCHER_DIR");
    if (rl_dir.empty()) rl_dir = core::games::RecompLauncherDataDir();
    auto catalog = std::make_unique<core::games::BuiltInCatalog>(EmbeddedGames());
    for (const std::string &e : catalog->Errors()) log::Error("games: {}", e);
    catalog_ = std::move(catalog);
    library_store_ = std::make_unique<core::games::JsonLibraryStore>(data_dir / "library.json");
    library_ = std::make_unique<core::games::GameLibrary>(*catalog_, *library_store_, rl_dir);
    probe_ = std::make_unique<core::system::NativeSystemProbe>();
    downloader_ = std::make_unique<core::system::HttpDownloader>();
    processes_ = std::make_unique<core::system::NativeProcessLauncher>();
    games_ = std::make_unique<core::games::GameService>(*library_, *probe_, *downloader_, *processes_, data_dir);
    RegisterPages();
}

void Application::RegisterPages() {
    pages_.Register(std::string(ui::SignInPage::kId), [this] { return std::make_unique<ui::SignInPage>(*signin_, stack_, *this, *text_); });
    pages_.Register(std::string(ui::HomePage::kId),
                    [this] { return std::make_unique<ui::HomePage>(stack_, *this, *signin_, *games_, *art_, selection_, *text_); });
    pages_.Register(std::string(ui::AddGamePage::kId),
                    [this] { return std::make_unique<ui::AddGamePage>(stack_, *this, *games_, *art_, selection_, *text_); });
    pages_.Register(std::string(ui::GamePage::kId),
                    [this] { return std::make_unique<ui::GamePage>(stack_, *this, *games_, *art_, selection_, *text_); });
    pages_.Register(std::string(ui::GameSettingsPage::kId),
                    [this] { return std::make_unique<ui::GameSettingsPage>(*games_, selection_, *text_); });
    pages_.Register(std::string(ui::GalleryPage::kId), [] { return std::make_unique<ui::GalleryPage>(); });
}

std::string_view Application::FirstPage() const {
    if (!options_.page.empty()) return options_.page;
    // Sign in with Discord comes first: the Infinity network needs it to play online
    return signin_->Snapshot().phase == core::identity::SignInSnapshot::Phase::SignedIn ? ui::HomePage::kId : ui::SignInPage::kId;
}

void Application::ToggleFullscreen() { host_.SetFullscreen(!host_.IsFullscreen()); }

bool Application::IsFullscreen() const { return host_.IsFullscreen(); }

bool Application::OpenUrl(const std::string &url) {
    if (!options_.screenshot.empty()) return true; // a screenshot run opens nothing
    const bool ok = SDL_OpenURL(url.c_str());
    if (!ok) log::Warning("browser: {} not opened: {}", url, SDL_GetError());
    return ok;
}

void Application::OnPicked(void *userdata, const char *const *files, int) {
    std::unique_ptr<Picking> picking(static_cast<Picking *>(userdata));
    std::string answer;
    if (!files) log::Warning("picker: {}", SDL_GetError());
    else if (files[0]) answer = files[0];
    const std::lock_guard lock(picking->app->picked_mutex_);
    picking->app->picked_[picking->id] = answer;
}

void Application::PickFolder(const std::string &id, const std::string &title) {
    {
        const std::lock_guard lock(picked_mutex_);
        picked_[id] = std::nullopt;
    }
    auto *picking = new Picking{this, id, {}, {}, {}};
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, host_.Window());
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title.c_str());
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFOLDER, &Application::OnPicked, picking, props);
    SDL_DestroyProperties(props);
}

void Application::PickFile(const std::string &id, const std::string &title, const std::string &extensions) {
    {
        const std::lock_guard lock(picked_mutex_);
        picked_[id] = std::nullopt;
    }
    auto *picking = new Picking{this, id, title, extensions, {}};
    picking->filter.name = picking->filter_name.c_str();
    picking->filter.pattern = picking->filter_pattern.c_str();
    const SDL_PropertiesID props = SDL_CreateProperties();
    SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_WINDOW_POINTER, host_.Window());
    SDL_SetStringProperty(props, SDL_PROP_FILE_DIALOG_TITLE_STRING, title.c_str());
    if (!extensions.empty()) {
        SDL_SetPointerProperty(props, SDL_PROP_FILE_DIALOG_FILTERS_POINTER, &picking->filter);
        SDL_SetNumberProperty(props, SDL_PROP_FILE_DIALOG_NFILTERS_NUMBER, 1);
    }
    SDL_ShowFileDialogWithProperties(SDL_FILEDIALOG_OPENFILE, &Application::OnPicked, picking, props);
    SDL_DestroyProperties(props);
}

std::optional<std::string> Application::TakePicked(const std::string &id) {
    const std::lock_guard lock(picked_mutex_);
    const auto it = picked_.find(id);
    if (it == picked_.end() || !it->second) return std::nullopt;
    std::optional<std::string> answer = std::move(it->second);
    picked_.erase(it);
    return answer;
}

void Application::HandleEvents() {
    const bool shooting = !options_.screenshot.empty();
    SDL_Event e;
    while (SDL_PollEvent(&e)) {
        if (e.type == SDL_EVENT_QUIT) quit_ = true;
        if (e.type == SDL_EVENT_GAMEPAD_ADDED || e.type == SDL_EVENT_GAMEPAD_REMOVED) input_->RefreshPads();
        if (e.type == SDL_EVENT_KEY_DOWN && e.key.scancode == SDL_SCANCODE_F11 && !e.key.repeat) ToggleFullscreen();
        if (shooting) continue; // a screenshot run ignores the player's input
        host_.ToRenderCoordinates(&e);
        input_->Event(e);
    }
}

int Application::Run() {
    signin_->Start();
    if (!pages_.Has(FirstPage())) {
        log::Error("no page \"{}\"", FirstPage());
        return 2;
    }
    ui::HostOptions host_options;
    host_options.width = options_.width, host_options.height = options_.height;
    host_options.fullscreen = options_.fullscreen;
    host_options.hidden = !options_.screenshot.empty();
    if (!host_.Open(host_options)) {
        log::Error("{}", host_.Error());
        SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Infinity Launcher", host_.Error().c_str(), nullptr);
        return 1;
    }
    input_ = std::make_unique<ui::SdlInput>();
    art_ = std::make_unique<EmbeddedGameArt>(host_.Renderer());
    if (const char *game = SDL_getenv("INFINITY_SELECT_GAME")) selection_.game_id = game; // --page game in a screenshot
    ui_.theme = kit::Theme(kit::Scheme::Dark, kit::Contrast::Normal);
    ui_.strings.ok = std::string(text_->Get("hint.select"));
    ui_.strings.back = std::string(text_->Get("hint.back"));

    stack_.Reset(FirstPage());
    stack_.Commit(&ui_, SDL_GetTicks());

    int exit_code = 0;
    for (int frame = 1; !quit_; ++frame) {
        HandleEvents();
        kit::Input in = input_->Take(ui_.KeyboardOpen());
        ui_.SetPadFamily(input_->Family(), input_->Layout());
        float pw = 0, ph = 0;
        ImDrawList *draw_list = host_.BeginFrame(ui_, in.now_ms, &pw, &ph);
        ui_.BeginFrame(draw_list, pw, ph, in);
        stack_.Frame(ui_);
        ui_.EndFrame();
        host_.EndFrame(ui_);
        if (!options_.screenshot.empty() && frame >= options_.screenshot_frame) {
            exit_code = host_.SaveScreenshot(options_.screenshot) ? 0 : 1;
            if (exit_code == 0) log::Info("screenshot: {}", options_.screenshot.string());
            quit_ = true;
        }
        host_.Present();
        stack_.Commit(&ui_, SDL_GetTicks());
    }
    return exit_code;
}

} // namespace infinity::app
