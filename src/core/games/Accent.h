#pragma once

#include <cstdint>

namespace infinity::core::games {

// The colour a picture lives by, 0xFFRRGGBB: the mean of its liveliest pixels of the hue it has the most of, light enough to be
// read on a dark page. 0: it has none (black and white). rgba: 4 bytes a pixel, pitch bytes a line. As the network's site
// suggests an app's (InfinityMP's portal, src/art.rs).
uint32_t AccentOf(const uint8_t *rgba, int width, int height, int pitch);

} // namespace infinity::core::games
