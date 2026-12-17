#pragma once

#include <string>
#include <vector>

#include "ui/pages/GamePages.h"

namespace infinity::ui::media {

// The computer's microphones, outputs and cameras, for a game's online options: listed by the ids a game's online mod
// stores (a microphone or an output by the system's endpoint id, a camera by its name), and tested in the launcher.
// Nothing is opened until a test starts, and a page stops its tests when it leaves.

enum class DeviceKind { Microphone, Speaker, Camera };

struct MediaDevice {
    std::string id;   // what the setting stores (never "": that is the system's default)
    std::string name; // what the player reads
};

class IMediaDevices {
  public:
    virtual ~IMediaDevices() = default;
    // Lists them again (a page came on screen; a device may have been plugged in since).
    virtual void Refresh() = 0;
    virtual const std::vector<MediaDevice> &List(DeviceKind kind) const = 0;
};

enum class TestState {
    Off,      // not started, or stopped
    Starting, // opening the device, or waiting for the system's permission
    Running,
    NoDevice, // none there (or the one asked for is gone)
    Denied,   // the system's privacy settings refuse it
    Failed,   // it could not be opened (another program has it, a driver refused)
};

// A microphone's test: its level (what would leave the computer, after its volume), and the voice played back on the
// output ("hear myself"). Volumes are linear gains, 0..1.
class IMicrophoneTest {
  public:
    virtual ~IMicrophoneTest() = default;
    // Starts it, or changes its devices ("": the system's default). Again with the same devices: nothing reopened.
    virtual void Start(const std::string &microphone, const std::string &output) = 0;
    virtual void Stop() = 0; // the devices are let go at once
    virtual void SetHearing(bool on) = 0;
    virtual void SetVolumes(float microphone, float output) = 0;
    // The loudest part since the last call, 0..1 (0 while it does not run).
    virtual float TakeLevel() = 0;
    virtual TestState State() const = 0;
    // A short two-note chime on that output (the test's own while it runs), at that volume.
    virtual void Chime(const std::string &output, float volume) = 0;
};

// A camera's picture, shown only to the player.
class ICameraPreview {
  public:
    virtual ~ICameraPreview() = default;
    // Opens it ("": the first camera), or switches to another. Again with the same camera: only the mirror changes.
    virtual void Start(const std::string &camera, bool mirror) = 0;
    virtual void Stop() = 0;
    // Takes the newest picture into the texture it returns (empty until the first): call it every frame while shown.
    virtual Picture Frame() = 0;
    virtual TestState State() const = 0;
};

// Ids for devices known by name, as a mod that stores names tells them apart: the second of a name gets " (2)", the
// third " (3)"; in the order given.
std::vector<std::string> NamesAsIds(const std::vector<std::string> &names);

} // namespace infinity::ui::media
