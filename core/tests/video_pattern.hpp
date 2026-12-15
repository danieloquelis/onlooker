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

// The depth experiment (DESIGN.md, "Depth"): a distance for each pixel of
// the content, carried where the frame has room and uses none, the colour
// difference of the alpha half. In blue alone, or the same value in blue
// and red, to be averaged after decoding.
enum class Depth { none, blue, both };

// Packed frame `index` (onlooker_packed_frame_size bytes): smooth gradients
// and a disc that moves, in colour and in alpha. Alpha's colour difference
// is 128, or with `depth` a scene of distances as video levels (16 to 240):
// a slope from near to far, a square standing in front of it, the moving
// disc nearest, and a strip at the far end of the range.
std::vector<uint8_t> make(int width, int height, int index, Depth depth = Depth::none);

// Peak signal to noise, in decibels, of a decoded frame against the packed
// frame it came from: brightness (both halves) and colour difference.
struct Match {
    double luma_db = 0;
    double chroma_db = 0;          // all of the colour difference
    double colour_chroma_db = 0;   // the colour half's alone
};
Match compare(const std::vector<uint8_t>& packed, int width, int height, const onlooker_video_planes& decoded);

// How far the decoded distances are from the ones sent, counted in video
// levels: errors[e] is how many values were e levels off. `inside` is where
// the scene is smooth for two values around; `edge` is the rest, where one
// surface ends and another begins.
struct DepthErrors {
    std::vector<uint64_t> inside = std::vector<uint64_t>(256, 0);
    std::vector<uint64_t> edge = std::vector<uint64_t>(256, 0);
};
void compare_depth(const std::vector<uint8_t>& packed, int width, int height, const onlooker_video_planes& decoded,
                   Depth depth, DepthErrors& errors);

}  // namespace pattern
