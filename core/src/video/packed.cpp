#include "packed.hpp"

#include "tuning.hpp"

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

float depth_level(float metres) {
    if (!(metres > 0)) return 16.0f;   // also what is not a number
    float share = metres / tuning::kDepthRange;
    return 16.0f + 224.0f * (share > 1 ? 1.0f : share);
}

float depth_metres(float level) {
    float share = (level - 16.0f) / 224.0f;
    return tuning::kDepthRange * (share < 0 ? 0.0f : share > 1 ? 1.0f : share);
}

float real_in_front(float real, float level) {
    if (!(real > 0)) return 0;
    if (!(level < depth_level(tuning::kDepthRange) - tuning::kDepthFarSlack)) return 0;
    float past = (depth_metres(level) - real - tuning::kDepthMargin) / tuning::kDepthRamp;
    return past < 0 ? 0.0f : past > 1 ? 1.0f : past;
}

bool depth_summary(const uint8_t* chroma, size_t stride, int width, int height, DepthSummary& out) {
    out = DepthSummary{};
    if (!chroma || !packed_size_valid(width, height) || stride < static_cast<size_t>(width)) return false;
    const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height);
    // The rows under the colour's colour difference, the blue of each pair.
    const uint8_t* rows = chroma + (h / 2) * stride;
    uint32_t counts[256] = {};
    for (size_t y = 0; y < h / 2; y++)
        for (size_t x = 0; x < w; x += 2) counts[rows[y * stride + x]]++;
    for (int level = 0; level < 256; level++) {
        out.values += counts[level];
        if (level < 240) out.content += counts[level];
    }
    if (out.content == 0) return true;
    // Nearest: what 1 in 100 of the content is nearer than. The very
    // nearest value is the encoder's ringing at an edge, not a surface.
    bool have_nearest = false, have_median = false;
    uint64_t seen = 0;
    for (int level = 0; level < 240; level++) {
        seen += counts[level];
        if (!have_nearest && seen * 100 >= out.content) {
            out.nearest = depth_metres(static_cast<float>(level));
            have_nearest = true;
        }
        if (!have_median && seen * 2 >= out.content) {
            out.median = depth_metres(static_cast<float>(level));
            have_median = true;
        }
        if (seen * 100 >= static_cast<uint64_t>(out.content) * 99) {
            out.farthest = depth_metres(static_cast<float>(level));
            break;
        }
    }
    return true;
}

}  // namespace onlooker::video
