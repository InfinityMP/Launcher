#include "ui/media/SdlMedia.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>

#include "core/log/Log.h"
#include "ui/media/AudioEndpoints.h"

namespace infinity::ui::media {

namespace log = core::log;

namespace {

constexpr int kRate = 48000;
constexpr SDL_AudioSpec kVoiceSpec{SDL_AUDIO_F32, 1, kRate}; // what a voice chat sends: mono, 48 kHz
constexpr int kMaxQueued = kRate / 5 * static_cast<int>(sizeof(float)); // hear myself: at most 200 ms behind

std::vector<std::string> SdlAudioNames(bool capture) {
    std::vector<std::string> names;
    int n = 0;
    SDL_AudioDeviceID *ids = capture ? SDL_GetAudioRecordingDevices(&n) : SDL_GetAudioPlaybackDevices(&n);
    for (int i = 0; ids && i < n; ++i) {
        const char *name = SDL_GetAudioDeviceName(ids[i]);
        names.push_back(name ? name : "");
    }
    SDL_free(ids);
    return names;
}

// The system's ids where it has them, else the devices by name.
std::vector<MediaDevice> AudioDevices(bool capture) {
    std::vector<MediaDevice> list = SystemAudioEndpoints(capture);
    if (!list.empty()) return list;
    const std::vector<std::string> names = SdlAudioNames(capture);
    const std::vector<std::string> ids = NamesAsIds(names);
    for (size_t i = 0; i < names.size(); ++i) list.push_back({ids[i], names[i]});
    return list;
}

// SDL's device for an id ("" or one not there: the system's default, as the mod falls back to it).
SDL_AudioDeviceID SdlAudioDevice(bool capture, const std::string &id) {
    const SDL_AudioDeviceID fallback = capture ? SDL_AUDIO_DEVICE_DEFAULT_RECORDING : SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK;
    if (id.empty()) return fallback;
    std::string name;
    for (const MediaDevice &d : AudioDevices(capture))
        if (d.id == id) name = d.name;
    if (name.empty()) return fallback;
    int n = 0;
    SDL_AudioDeviceID *ids = capture ? SDL_GetAudioRecordingDevices(&n) : SDL_GetAudioPlaybackDevices(&n);
    SDL_AudioDeviceID found = fallback;
    for (int i = 0; ids && i < n; ++i)
        if (const char *s = SDL_GetAudioDeviceName(ids[i]); s && name == s) {
            found = ids[i];
            break;
        }
    SDL_free(ids);
    return found;
}

// The cameras as SDL lists them, with their ids.
struct Camera {
    SDL_CameraID sdl;
    MediaDevice device;
};
std::vector<Camera> Cameras() {
    std::vector<Camera> out;
    int n = 0;
    SDL_CameraID *ids = SDL_GetCameras(&n);
    std::vector<std::string> names;
    for (int i = 0; ids && i < n; ++i) {
        const char *name = SDL_GetCameraName(ids[i]);
        names.push_back(name ? name : "");
    }
    const std::vector<std::string> keys = NamesAsIds(names);
    for (size_t i = 0; i < names.size(); ++i) out.push_back({ids[i], {keys[i], names[i]}});
    SDL_free(ids);
    return out;
}

// The smallest picture at least 640 across (a preview needs no more), the fastest of those; else the largest.
std::optional<SDL_CameraSpec> PreviewSpec(SDL_CameraID camera) {
    int n = 0;
    SDL_CameraSpec **specs = SDL_GetCameraSupportedFormats(camera, &n);
    std::optional<SDL_CameraSpec> best;
    auto score = [](const SDL_CameraSpec &s) {
        const double area = static_cast<double>(s.width) * s.height;
        const double fps = s.framerate_denominator ? static_cast<double>(s.framerate_numerator) / s.framerate_denominator : 0;
        return std::pair{s.width >= 640 ? area : std::numeric_limits<double>::max() / 2 - area, -fps};
    };
    for (int i = 0; specs && i < n; ++i)
        if (!best || score(*specs[i]) < score(*best)) best = *specs[i];
    SDL_free(specs);
    return best;
}

} // namespace

std::vector<std::string> NamesAsIds(const std::vector<std::string> &names) {
    std::vector<std::string> ids;
    for (const std::string &name : names) {
        std::string id = name;
        for (int k = 2; std::find(ids.begin(), ids.end(), id) != ids.end(); ++k) id = name + " (" + std::to_string(k) + ")";
        ids.push_back(std::move(id));
    }
    return ids;
}

// ---- the lists

SdlMediaDevices::SdlMediaDevices() = default;
SdlMediaDevices::~SdlMediaDevices() = default;

void SdlMediaDevices::Refresh() {
    microphones_.clear(), speakers_.clear(), cameras_.clear();
    if (audio_.Want()) microphones_ = AudioDevices(true), speakers_ = AudioDevices(false);
    else log::Warning("media: no audio ({})", SDL_GetError());
    if (camera_.Want())
        for (const Camera &c : Cameras()) cameras_.push_back(c.device);
    else log::Warning("media: no cameras ({})", SDL_GetError());
}

const std::vector<MediaDevice> &SdlMediaDevices::List(DeviceKind kind) const {
    switch (kind) {
    case DeviceKind::Microphone: return microphones_;
    case DeviceKind::Speaker: return speakers_;
    case DeviceKind::Camera: return cameras_;
    }
    return microphones_;
}

// ---- the microphone

SdlMicrophoneTest::SdlMicrophoneTest() = default;
SdlMicrophoneTest::~SdlMicrophoneTest() { Stop(); }

void SdlMicrophoneTest::Start(const std::string &microphone, const std::string &output) {
    if (mic_ && microphone == mic_id_ && output == out_id_) return;
    if (state_ != TestState::Off && microphone == mic_id_ && output == out_id_) return; // it failed with these: not again every frame
    Stop();
    mic_id_ = microphone, out_id_ = output;
    if (!audio_.Want()) {
        state_ = TestState::Failed;
        log::Warning("media: no audio ({})", SDL_GetError());
        return;
    }
    if (SdlAudioNames(true).empty()) {
        state_ = TestState::NoDevice;
        return;
    }
    mic_ = SDL_OpenAudioDeviceStream(SdlAudioDevice(true, microphone), &kVoiceSpec, &SdlMicrophoneTest::Captured, this);
    if (!mic_) {
        state_ = TestState::Failed;
        log::Warning("media: the microphone did not open ({})", SDL_GetError());
        return;
    }
    OpenOutput(output); // without it the level still shows
    SDL_ResumeAudioStreamDevice(mic_);
    state_ = TestState::Running;
}

void SdlMicrophoneTest::Stop() {
    if (mic_) SDL_DestroyAudioStream(mic_); // waits for its callback: nothing feeds the output after this
    mic_ = nullptr;
    CloseOutput();
    peak_ = 0;
    state_ = TestState::Off;
    mic_id_.clear(), out_id_.clear();
}

bool SdlMicrophoneTest::OpenOutput(const std::string &output) {
    std::lock_guard lock(out_lock_);
    if (out_) return true;
    out_ = SDL_OpenAudioDeviceStream(SdlAudioDevice(false, output), &kVoiceSpec, nullptr, nullptr);
    if (!out_) {
        log::Warning("media: the output did not open ({})", SDL_GetError());
        return false;
    }
    SDL_ResumeAudioStreamDevice(out_);
    return true;
}

void SdlMicrophoneTest::CloseOutput() {
    std::lock_guard lock(out_lock_);
    if (out_) SDL_DestroyAudioStream(out_);
    out_ = nullptr;
}

void SDLCALL SdlMicrophoneTest::Captured(void *self, SDL_AudioStream *stream, int additional, int) {
    static_cast<SdlMicrophoneTest *>(self)->OnCaptured(stream, additional);
}

// SDL's audio thread: the level, and the voice to the output while hearing.
void SdlMicrophoneTest::OnCaptured(SDL_AudioStream *stream, int additional) {
    if (additional <= 0) return;
    buffer_.resize(static_cast<size_t>(additional) / sizeof(float));
    const int got = SDL_GetAudioStreamData(stream, buffer_.data(), static_cast<int>(buffer_.size() * sizeof(float)));
    if (got <= 0) return;
    const size_t n = static_cast<size_t>(got) / sizeof(float);
    const float gain = mic_gain_;
    float peak = 0;
    for (size_t i = 0; i < n; ++i) {
        buffer_[i] = std::clamp(buffer_[i] * gain, -1.0f, 1.0f);
        peak = std::max(peak, std::fabs(buffer_[i]));
    }
    for (float was = peak_; peak > was && !peak_.compare_exchange_weak(was, peak);) {
    }
    if (!hearing_) return;
    const float out_gain = out_gain_;
    for (size_t i = 0; i < n; ++i) buffer_[i] *= out_gain;
    std::lock_guard lock(out_lock_);
    if (!out_) return;
    if (SDL_GetAudioStreamQueued(out_) > kMaxQueued) SDL_ClearAudioStream(out_); // never let the echo drift behind
    SDL_PutAudioStreamData(out_, buffer_.data(), static_cast<int>(n * sizeof(float)));
}

// A two-note chime (A5, then D6), each note a decaying sine: the one an online mod's voice test plays.
void SdlMicrophoneTest::Chime(const std::string &output, float volume) {
    if (!audio_.Want()) return;
    if (!mic_) {
        CloseOutput(); // the output asked now, not the one an earlier chime opened
        out_id_ = output;
    }
    if (!OpenOutput(out_id_)) return;
    constexpr int kFrames = kRate / 2, kSecond = 8000;
    std::vector<float> chime(kFrames);
    const float gain = 0.35f * std::clamp(volume, 0.0f, 1.0f);
    for (int i = 0; i < kFrames; ++i) {
        const bool second = i >= kSecond;
        const double t = static_cast<double>(second ? i - kSecond : i) / kRate;
        const double hz = second ? 1174.66 : 880.0;
        chime[static_cast<size_t>(i)] = gain * static_cast<float>(std::sin(2.0 * 3.14159265358979 * hz * t) * std::exp(-t * (second ? 7.0 : 14.0)));
    }
    std::lock_guard lock(out_lock_);
    if (out_) SDL_PutAudioStreamData(out_, chime.data(), static_cast<int>(chime.size() * sizeof(float)));
}

// ---- the camera

SdlCameraPreview::SdlCameraPreview(SDL_Renderer *renderer) : renderer_(renderer) {}
SdlCameraPreview::~SdlCameraPreview() { Stop(); }

void SdlCameraPreview::Start(const std::string &camera, bool mirror) {
    mirror_ = mirror;
    if (state_ != TestState::Off && camera == camera_id_) return; // open (or refused: not asked again every frame)
    Stop();
    camera_id_ = camera;
    if (!part_.Want()) {
        state_ = TestState::Failed;
        log::Warning("media: no cameras ({})", SDL_GetError());
        return;
    }
    const std::vector<Camera> cameras = Cameras();
    const auto it = std::find_if(cameras.begin(), cameras.end(), [&](const Camera &c) { return camera.empty() || c.device.id == camera; });
    if (it == cameras.end()) {
        state_ = TestState::NoDevice;
        return;
    }
    const std::optional<SDL_CameraSpec> spec = PreviewSpec(it->sdl);
    camera_ = SDL_OpenCamera(it->sdl, spec ? &*spec : nullptr);
    if (!camera_) {
        state_ = TestState::Failed;
        log::Warning("media: the camera did not open ({})", SDL_GetError());
        return;
    }
    state_ = TestState::Starting;
}

void SdlCameraPreview::Stop() {
    if (camera_) SDL_CloseCamera(camera_);
    if (texture_) SDL_DestroyTexture(texture_);
    camera_ = nullptr, texture_ = nullptr, have_ = false;
    state_ = TestState::Off;
    camera_id_.clear();
}

Picture SdlCameraPreview::Frame() {
    if (!camera_) return {};
    const SDL_CameraPermissionState permission = SDL_GetCameraPermissionState(camera_);
    if (permission == SDL_CAMERA_PERMISSION_STATE_DENIED) {
        SDL_CloseCamera(camera_);
        camera_ = nullptr, have_ = false;
        state_ = TestState::Denied;
        return {};
    }
    if (permission != SDL_CAMERA_PERMISSION_STATE_APPROVED) return {};
    // the newest frame only: older ones are let go unseen
    SDL_Surface *frame = SDL_AcquireCameraFrame(camera_, nullptr);
    for (SDL_Surface *next = frame ? SDL_AcquireCameraFrame(camera_, nullptr) : nullptr; next; next = SDL_AcquireCameraFrame(camera_, nullptr)) {
        SDL_ReleaseCameraFrame(camera_, frame);
        frame = next;
    }
    if (frame) {
        SDL_Surface *rgba = SDL_ConvertSurface(frame, SDL_PIXELFORMAT_RGBA32);
        SDL_ReleaseCameraFrame(camera_, frame);
        if (rgba) {
            if (mirror_) SDL_FlipSurface(rgba, SDL_FLIP_HORIZONTAL);
            float tw = 0, th = 0;
            if (texture_ && (!SDL_GetTextureSize(texture_, &tw, &th) || static_cast<int>(tw) != rgba->w || static_cast<int>(th) != rgba->h)) {
                SDL_DestroyTexture(texture_);
                texture_ = nullptr;
            }
            if (!texture_) texture_ = SDL_CreateTexture(renderer_, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, rgba->w, rgba->h);
            if (texture_ && SDL_UpdateTexture(texture_, nullptr, rgba->pixels, rgba->pitch)) have_ = true, state_ = TestState::Running;
            SDL_DestroySurface(rgba);
        }
    }
    if (!have_ || !texture_) return {};
    float w = 0, h = 0;
    SDL_GetTextureSize(texture_, &w, &h);
    return {static_cast<ImTextureID>(reinterpret_cast<intptr_t>(texture_)), w, h};
}

} // namespace infinity::ui::media
