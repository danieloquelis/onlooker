// The packed frame: one video frame holding the extra view twice, colour on
// top and alpha below (PROTOCOL.md, "The frame"), laid out the way a 4:2:0
// encoder takes it. One byte a sample, rows of `width` bytes, no padding:
//
//   rows 0 to h-1         brightness of the colour half
//   rows h to 2h-1        alpha, as brightness
//   rows 2h to 2.5h-1     colour difference of the colour half at half size,
//                         blue and red taking turns along a row
//   rows 2.5h to 3h-1     colour difference of the alpha half: 128
//
// `width` by `height` is one half, the picture. The encoded frame is `width`
// by `2 * height`, and the packed frame is `width * 3 * height` bytes. An
// engine's shader writes this into a one-byte target `width` by `3 * height`.
//
// An encoder has its own layout in memory, with padded rows and the colour
// difference where it wants it. copy_packed puts a packed frame into it.
#pragma once

#include <cstddef>
#include <cstdint>

namespace onlooker::video {

// Width and height of the picture must be even (the colour difference is at
// half size), and fit the packet header's 16 bits.
bool packed_size_valid(int width, int height);

// 0 if the size is not valid.
size_t packed_frame_bytes(int width, int height);

// Where an encoder wants each plane, in bytes from the start of its buffer.
// The coded frame is `width` by `2 * height` of the picture.
struct PlaneLayout {
    size_t luma_offset = 0;
    size_t luma_stride = 0;     // bytes from one row to the next
    size_t blue_offset = 0;     // first blue difference value
    size_t red_offset = 0;      // first red difference value
    size_t chroma_stride = 0;   // bytes from one row of colour difference to the next
    size_t chroma_step = 0;     // bytes from one value to the next along a row: 2 interleaved, 1 planar
};

// The two layouts Android encoders take from memory. `stride` and `rows` are
// the luma plane's row stride and height in rows (its slice height), which
// may be larger than the frame; both at least the coded frame's.
//   semi-planar (NV12): the luma plane, then rows of blue and red taking turns
//   planar (I420): the luma plane, then all blue, then all red, each at half
//   the stride
PlaneLayout semi_planar_layout(size_t stride, size_t rows);
PlaneLayout planar_layout(size_t stride, size_t rows);

// The bytes a buffer must have for the layout to hold a frame of this size.
size_t layout_bytes(const PlaneLayout& layout, int width, int height);

// A distance from the lens, along the way it looks, as the level that
// carries it in the packed frame and back (the depth experiment: the blue
// colour difference of the alpha half, DESIGN.md, "Depth"). The video's
// levels 16 to 240 are laid evenly over 0 to tuning::kDepthRange metres.
// 240 is that far, farther, or nothing there. Not rounded: a shader writes
// what the first gives, and what a decoder hands back goes into the second.
float depth_level(float metres);
float depth_metres(float level);

// The rule of depth (DESIGN.md, "Depth"): how much of the real thing shows
// in front of content, 0 (the content covers it) to 1 (it covers the
// content). `real` is the phone's own measure of the real thing there, in
// metres; `level` is the content's distance as the frame carries it.
//   - No distance for the content (far), or none for the real thing (not
//     above 0, or not a number): 0. The content stays, as without depth.
//   - The real thing nearer than the content by tuning::kDepthMargin: 0
//     there, rising to 1 over tuning::kDepthRamp more.
// A phone's shader does the same sum on every pixel, with the numbers from
// here, and is tested against this.
float real_in_front(float real, float level);

// What the distances in a packed frame say, for checks and logs.
struct DepthSummary {
    uint32_t values = 0;     // distances in the frame, one for each two by two pixels
    uint32_t content = 0;    // of those, nearer than "far"
    float nearest = 0;       // metres: 1 in 100 of the content is nearer; 0 if there is none
    float median = 0;        // of those nearer than far, metres
    float farthest = 0;      // metres: 99 in 100 of the content are nearer
};
// `chroma` is the frame's colour difference, blue and red taking turns,
// rows `stride` bytes apart: a packed frame's from its row 2h (stride
// `width`), or a decoded frame's own plane. False if the size is not valid.
bool depth_summary(const uint8_t* chroma, size_t stride, int width, int height, DepthSummary& out);

// Copies a packed frame into an encoder's buffer. False, and nothing
// written, if the size is not valid, the layout's strides are too small for
// the width, or the buffer is smaller than layout_bytes.
bool copy_packed(const uint8_t* packed, int width, int height, const PlaneLayout& layout, uint8_t* out,
                 size_t out_size);

}  // namespace onlooker::video
