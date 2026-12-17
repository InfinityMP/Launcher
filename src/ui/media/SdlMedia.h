#pragma once

#include <SDL3/SDL.h>

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

#include "ui/media/MediaDevices.h"

namespace infinity::ui::media {

// One of SDL's parts (audio, camera), started when first wanted and stopped with its owner.
class SdlPart {
  public:
    explicit SdlPart(SDL_InitFlags flags) : flags_(flags) {}
    ~SdlPart() {
        if (on_) SDL_QuitSubSystem(flags_);
    }
    SdlPart(const SdlPart &) = delete;
    SdlPart &operator=(const SdlPart &) = delete;
    bool Want() { return on_ = on_ || SDL_InitSubSystem(flags_); }

  private:
    SDL_InitFlags flags_;
    bool on_ = false;
};

// The devices through SDL3's audio and camera: SDL opens them; their ids are the system's (a microphone or an output by
// its endpoint id on Windows, as WASAPI names it; by its name elsewhere), a camera by its name. SDL's audio and camera
// parts are started with the first service and stopped with the last.
class SdlMediaDevices final : public IMediaDevices {
  public:
    SdlMediaDevices();
    ~SdlMediaDevices() override;
    SdlMediaDevices(const SdlMediaDevices &) = delete;
    SdlMediaDevices &operator=(const SdlMediaDevices &) = delete;

    void Refresh() override;
    const std::vector<MediaDevice> &List(DeviceKind kind) const override;

  private:
    SdlPart audio_{SDL_INIT_AUDIO}, camera_{SDL_INIT_CAMERA};
    std::vector<MediaDevice> microphones_, speakers_, cameras_;
};

class SdlMicrophoneTest final : public IMicrophoneTest {
  public:
    SdlMicrophoneTest();
    ~SdlMicrophoneTest() override;
    SdlMicrophoneTest(const SdlMicrophoneTest &) = delete;
    SdlMicrophoneTest &operator=(const SdlMicrophoneTest &) = delete;

    void Start(const std::string &microphone, const std::string &output) override;
    void Stop() override;
    void SetHearing(bool on) override { hearing_ = on; }
    void SetVolumes(float microphone, float output) override { mic_gain_ = microphone, out_gain_ = output; }
    float TakeLevel() override { return peak_.exchange(0.0f); }
    TestState State() const override { return state_; }
    void Chime(const std::string &output, float volume) override;

  private:
    static void SDLCALL Captured(void *self, SDL_AudioStream *stream, int additional, int total);
    void OnCaptured(SDL_AudioStream *stream, int additional);
    bool OpenOutput(const std::string &output);
    void CloseOutput();

    SdlPart audio_{SDL_INIT_AUDIO};
    SDL_AudioStream *mic_ = nullptr, *out_ = nullptr;
    std::mutex out_lock_; // out_ is fed from SDL's audio thread (hear myself) and from the page (the chime)
    std::string mic_id_, out_id_;
    TestState state_ = TestState::Off;
    std::atomic<bool> hearing_{false};
    std::atomic<float> mic_gain_{1.0f}, out_gain_{1.0f}, peak_{0.0f};
    std::vector<float> buffer_; // the audio thread's
};

class SdlCameraPreview final : public ICameraPreview {
  public:
    explicit SdlCameraPreview(SDL_Renderer *renderer);
    ~SdlCameraPreview() override;
    SdlCameraPreview(const SdlCameraPreview &) = delete;
    SdlCameraPreview &operator=(const SdlCameraPreview &) = delete;

    void Start(const std::string &camera, bool mirror) override;
    void Stop() override;
    Picture Frame() override;
    TestState State() const override { return state_; }

  private:
    SdlPart part_{SDL_INIT_CAMERA};
    SDL_Renderer *renderer_;
    SDL_Camera *camera_ = nullptr;
    SDL_Texture *texture_ = nullptr;
    std::string camera_id_;
    bool mirror_ = false, have_ = false;
    TestState state_ = TestState::Off;
};

} // namespace infinity::ui::media
