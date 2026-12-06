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

// Copies a packed frame into an encoder's buffer. False, and nothing
// written, if the size is not valid, the layout's strides are too small for
// the width, or the buffer is smaller than layout_bytes.
bool copy_packed(const uint8_t* packed, int width, int height, const PlaneLayout& layout, uint8_t* out,
                 size_t out_size);

}  // namespace onlooker::video
