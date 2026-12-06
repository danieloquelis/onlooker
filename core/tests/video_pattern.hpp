// A synthetic packed frame that changes from frame to frame, and the
// comparison of a decoded frame with it. The encoder check makes these on the
// device; the video check decodes them on a Mac and compares. A wrong row
// stride, slice height or plane order shows as a far lower match.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "onlooker/onlooker.h"

namespace pattern {

// The timestamp of frame `index`, and back. Frames are 1 / fps apart from
// kStart seconds.
constexpr double kStart = 100.0;
double timestamp(int index, int fps);
int index(double timestamp, int fps);

// Packed frame `index` (onlooker_packed_frame_size bytes): smooth gradients
// and a disc that moves, in colour and in alpha. Alpha's colour difference is 128.
std::vector<uint8_t> make(int width, int height, int index);

// Peak signal to noise, in decibels, of a decoded frame against the packed
// frame it came from: brightness (both halves) and colour difference.
struct Match {
    double luma_db = 0;
    double chroma_db = 0;
};
Match compare(const std::vector<uint8_t>& packed, int width, int height, const onlooker_video_planes& decoded);

}  // namespace pattern
