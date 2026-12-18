#pragma once

#include <map>
#include <optional>
#include <string>

#include "core/games/GameService.h"
#include "core/games/GameSettings.h"
#include "core/games/SettingText.h"
#include "core/i18n/TextCatalog.h"
#include "ui/media/MediaDevices.h"
#include "ui/nav/Page.h"
#include "ui/pages/GamePages.h"

namespace infinity::ui {

// A game's online options: the options of its online mod as its infinity.json lists them ("online_options"), written to
// the mod's own settings file at once, in categories as the game's settings are. A device setting lists the computer's
// devices; its category tests them here: a microphone's level and "hear myself", a chime on the output, a camera's
// picture. A test runs only while asked for on screen, and every device is let go when the page or its category goes.
class OnlineOptionsPage final : public IPage {
  public:
    static constexpr std::string_view kId = "onlineoptions";

    OnlineOptionsPage(core::games::IGameService &games, GameSelection &selection, const core::i18n::ITextCatalog &text,
                      media::IMediaDevices &devices, media::IMicrophoneTest &microphone, media::ICameraPreview &camera);

    std::string_view Id() const override { return kId; }
    void OnEnter() override;
    void OnLeave() override { StopTests(); }
    void Frame(kit::Ui &ui) override;

  private:
    float DeviceRow(kit::Ui &ui, const core::games::SettingView &view, float x0, float y, float x1);
    float MicrophoneTest(kit::Ui &ui, const core::games::SettingView &microphone, float x0, float y, float x1);
    float LevelMeter(kit::Ui &ui, float x0, float y, float x1);
    float CameraTest(kit::Ui &ui, const core::games::SettingView &camera, float x0, float y, float x1);
    // A device setting's view, of this kind ("microphone", "speaker", "camera"), in this category ("" any).
    std::optional<core::games::SettingView> DeviceView(const std::string &kind, const std::string *group) const;
    // A volume slider's value as a gain: the square law, as a voice chat hears it (half is a quarter of the amplitude).
    float Gain(const std::string &volume_key) const;
    void StopTests();

    core::games::IGameService &games_;
    GameSelection &selection_;
    const core::i18n::ITextCatalog &text_;
    const core::games::ManifestText words_; // the options' words: keys of the launcher's texts, its Off and On
    media::IMediaDevices &devices_;
    media::IMicrophoneTest &microphone_;
    media::ICameraPreview &camera_;
    std::optional<core::games::GameSettings> settings_;
    std::string name_, error_;
    std::string shown_game_, shown_category_;
    int category_ = 0;
    std::map<std::string, float> slides_;
    bool testing_microphone_ = false, hearing_ = false, testing_camera_ = false;
    float level_ = 0; // the meter's bar: up at once, down slowly
};

} // namespace infinity::ui
