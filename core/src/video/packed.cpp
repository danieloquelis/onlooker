#include "packed.hpp"

#include <algorithm>
#include <cstring>

namespace onlooker::video {

bool packed_size_valid(int width, int height) {
    return width > 0 && height > 0 && width % 2 == 0 && height % 2 == 0 && width <= 65535 && height <= 65535;
}

size_t packed_frame_bytes(int width, int height) {
    if (!packed_size_valid(width, height)) return 0;
    return static_cast<size_t>(width) * 3 * static_cast<size_t>(height);
}

PlaneLayout semi_planar_layout(size_t stride, size_t rows) {
    PlaneLayout l;
    l.luma_offset = 0;
    l.luma_stride = stride;
    l.blue_offset = stride * rows;
    l.red_offset = l.blue_offset + 1;
    l.chroma_stride = stride;
    l.chroma_step = 2;
    return l;
}

PlaneLayout planar_layout(size_t stride, size_t rows) {
    PlaneLayout l;
    l.luma_offset = 0;
    l.luma_stride = stride;
    l.blue_offset = stride * rows;
    l.chroma_stride = stride / 2;
    l.red_offset = l.blue_offset + l.chroma_stride * (rows / 2);
    l.chroma_step = 1;
    return l;
}

namespace {

// One past the last byte the layout touches for a frame of this size.
size_t layout_end(const PlaneLayout& l, size_t width, size_t coded_rows) {
    size_t chroma_rows = coded_rows / 2, chroma_values = width / 2;
    size_t luma_end = l.luma_offset + (coded_rows - 1) * l.luma_stride + width;
    size_t last = (chroma_rows - 1) * l.chroma_stride + (chroma_values - 1) * l.chroma_step + 1;
    return std::max({luma_end, l.blue_offset + last, l.red_offset + last});
}

bool layout_fits(const PlaneLayout& l, size_t width) {
    size_t chroma_values = width / 2;
    if (l.luma_stride < width || l.chroma_step == 0) return false;
    if (l.chroma_stride < (chroma_values - 1) * l.chroma_step + 1) return false;
    return true;
}

}  // namespace

size_t layout_bytes(const PlaneLayout& layout, int width, int height) {
    if (!packed_size_valid(width, height) || !layout_fits(layout, static_cast<size_t>(width))) return 0;
    return layout_end(layout, static_cast<size_t>(width), 2 * static_cast<size_t>(height));
}

bool copy_packed(const uint8_t* packed, int width, int height, const PlaneLayout& l, uint8_t* out,
                 size_t out_size) {
    if (!packed || !out) return false;
    size_t need = layout_bytes(l, width, height);
    if (need == 0 || out_size < need) return false;
    const size_t w = static_cast<size_t>(width), coded = 2 * static_cast<size_t>(height);

    for (size_t row = 0; row < coded; row++) std::memcpy(out + l.luma_offset + row * l.luma_stride, packed + row * w, w);

    const uint8_t* chroma = packed + w * coded;
    const size_t rows = coded / 2, values = w / 2;
    if (l.chroma_step == 2 && l.red_offset == l.blue_offset + 1) {
        // Interleaved in the same order as the packed frame: whole rows at once.
        for (size_t row = 0; row < rows; row++)
            std::memcpy(out + l.blue_offset + row * l.chroma_stride, chroma + row * w, w);
        return true;
    }
    for (size_t row = 0; row < rows; row++) {
        const uint8_t* from = chroma + row * w;
        uint8_t* blue = out + l.blue_offset + row * l.chroma_stride;
        uint8_t* red = out + l.red_offset + row * l.chroma_stride;
        for (size_t x = 0; x < values; x++) {
            blue[x * l.chroma_step] = from[2 * x];
            red[x * l.chroma_step] = from[2 * x + 1];
        }
    }
    return true;
}

}  // namespace onlooker::video
