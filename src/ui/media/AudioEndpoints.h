#pragma once

#include <vector>

#include "ui/media/MediaDevices.h"

namespace infinity::ui::media {

// The system's active audio endpoints with their own ids (Windows: IMMDevice::GetId, the id a WASAPI program such as an
// online mod's voice library stores; the name is the endpoint's friendly name, which SDL names it by too). Empty where
// the system has no such ids: the devices are then known by their names.
std::vector<MediaDevice> SystemAudioEndpoints(bool capture);

} // namespace infinity::ui::media
