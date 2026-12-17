#include "app/Application.h"

#include "app/EmbeddedData.h"
#include "core/log/Log.h"
#include "ui/pages/GalleryPage.h"
#include "ui/pages/HomePage.h"

namespace infinity::app {

namespace log = core::log;

Application::Application(Options options) : options_(std::move(options)) {
    text_ = std::make_shared<core::i18n::LangCatalog>(core::i18n::LangCatalog::Parse(EmbeddedEnglishText()));
    RegisterPages();
}

void Application::RegisterPages() {
    pages_.Register(std::string(ui::HomePage::kId), [this] { return std::make_unique<ui::HomePage>(stack_, *this, *text_); });
    pages_.Register(std::string(ui::GalleryPage::kId), [] { return std::make_unique<ui::GalleryPage>(); });
}

std::string_view Application::FirstPage() const {
    if (!options_.page.empty()) return options_.page;
    return ui::HomePage::kId;
}

void Application::ToggleFullscreen() { host_.SetFullscreen(!host_.IsFullscreen()); }

bool Application::IsFullscreen() const { return host_.IsFullscreen(); }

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
