#include "video_pattern.hpp"

#include <cmath>
#include <cstdlib>

namespace pattern {

namespace {

constexpr double kPi = 3.14159265358979323846;

uint8_t level(double v) {   // 0..1 to video range
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    return static_cast<uint8_t>(std::lround(16 + 219 * v));
}

uint8_t difference(double v) {   // -0.5..0.5 to video range
    v = v < -0.5 ? -0.5 : v > 0.5 ? 0.5 : v;
    return static_cast<uint8_t>(std::lround(128 + 224 * v));
}

double db(double squared_error, double count) {
    double mse = squared_error / count;
    return mse <= 0 ? 99 : 10 * std::log10(255.0 * 255.0 / mse);
}

}  // namespace

double timestamp(int index, int fps) { return kStart + static_cast<double>(index) / fps; }

int index(double t, int fps) { return static_cast<int>(std::lround((t - kStart) * fps)); }

std::vector<uint8_t> make(int width, int height, int index, Depth depth) {
    const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height);
    std::vector<uint8_t> f(onlooker_packed_frame_size(width, height), 128);
    if (f.empty()) return f;
    const double phase = index / 60.0;
    const double cx = width * (0.2 + 0.6 * (0.5 + 0.5 * std::sin(2 * kPi * phase))), cy = height * 0.5;
    const double radius = height / 6.0;
    auto inside = [&](double x, double y) {
        double d = std::hypot(x - cx, y - cy);
        return d <= radius - 1 ? 1.0 : d >= radius + 1 ? 0.0 : (radius + 1 - d) / 2;
    };
    for (size_t y = 0; y < h; y++) {
        for (size_t x = 0; x < w; x++) {
            double u = double(x) / w, v = double(y) / h, disc = inside(double(x), double(y));
            double colour = 0.2 + 0.5 * (0.5 + 0.5 * std::sin(2 * kPi * (u + phase))) * v;
            double alpha = 0.3 + 0.3 * u;
            f[y * w + x] = level(colour * (1 - disc) + 0.9 * disc);
            f[(h + y) * w + x] = level(alpha * (1 - disc) + disc);
        }
    }
    uint8_t* chroma = f.data() + w * 2 * h;
    for (size_t y = 0; y < h / 2; y++) {
        for (size_t x = 0; x < w / 2; x++) {
            double u = 2.0 * x / w, v = 2.0 * y / h;
            chroma[y * w + 2 * x] = difference(0.25 * std::sin(2 * kPi * (u - phase)));
            chroma[y * w + 2 * x + 1] = difference(0.25 * std::cos(2 * kPi * v));
        }
    }
    if (depth == Depth::none) return f;
    // The scene of distances, one value for each two by two pixels of the
    // picture, in the rows under the colour's.
    uint8_t* far = chroma + (h / 2) * w;
    for (size_t y = 0; y < h / 2; y++) {
        for (size_t x = 0; x < w / 2; x++) {
            double u = 2.0 * x / w, v = 2.0 * y / h;
            double value = 60 + 140 * v;                                   // a slope, near at the top
            if (u > 0.9) value = 240;                                      // the far end of the range
            if (u > 0.55 && u < 0.8 && v > 0.15 && v < 0.6) value = 120;   // a square in front of the slope
            if (std::hypot(2.0 * x - cx, 2.0 * y - cy) <= radius) value = 40;   // the disc, nearest
            uint8_t byte = static_cast<uint8_t>(std::lround(value));
            far[y * w + 2 * x] = byte;
            far[y * w + 2 * x + 1] = depth == Depth::both ? byte : 128;
        }
    }
    return f;
}

Match compare(const std::vector<uint8_t>& packed, int width, int height, const onlooker_video_planes& d) {
    Match m;
    const size_t w = static_cast<size_t>(width), rows = 2 * static_cast<size_t>(height);
    if (packed.size() != onlooker_packed_frame_size(width, height) || d.width != width ||
        d.height != static_cast<int>(rows))
        return m;
    double luma = 0, chroma = 0;
    for (size_t y = 0; y < rows; y++)
        for (size_t x = 0; x < w; x++) {
            double e = double(packed[y * w + x]) - d.luma[y * d.luma_stride + x];
            luma += e * e;
        }
    const uint8_t* c = packed.data() + w * rows;
    for (size_t y = 0; y < rows / 2; y++)
        for (size_t x = 0; x < w; x++) {
            double e = double(c[y * w + x]) - d.chroma[y * d.chroma_stride + x];
            chroma += e * e;
        }
    double colour = 0;
    for (size_t y = 0; y < rows / 4; y++)
        for (size_t x = 0; x < w; x++) {
            double e = double(c[y * w + x]) - d.chroma[y * d.chroma_stride + x];
            colour += e * e;
        }
    m.luma_db = db(luma, double(w * rows));
    m.chroma_db = db(chroma, double(w * rows / 2));
    m.colour_chroma_db = db(colour, double(w * rows / 4));
    return m;
}

void compare_depth(const std::vector<uint8_t>& packed, int width, int height, const onlooker_video_planes& d,
                   Depth depth, DepthErrors& errors) {
    const size_t w = static_cast<size_t>(width), h = static_cast<size_t>(height);
    if (depth == Depth::none || packed.size() != onlooker_packed_frame_size(width, height) || d.width != width ||
        d.height != 2 * height)
        return;
    const size_t columns = w / 2, rows = h / 2;
    const uint8_t* sent = packed.data() + w * 2 * h + rows * w;
    const uint8_t* got = d.chroma + rows * d.chroma_stride;
    auto at = [&](size_t x, size_t y) { return int(sent[y * w + 2 * x]); };
    for (size_t y = 0; y < rows; y++)
        for (size_t x = 0; x < columns; x++) {
            int value = at(x, y);
            // Smooth here: nothing within two values differs by more than
            // the slope does over that far.
            bool smooth = true;
            for (int dy = -2; dy <= 2 && smooth; dy++)
                for (int dx = -2; dx <= 2 && smooth; dx++) {
                    long nx = long(x) + dx, ny = long(y) + dy;
                    if (nx < 0 || ny < 0 || nx >= long(columns) || ny >= long(rows)) continue;
                    smooth = std::abs(at(size_t(nx), size_t(ny)) - value) <= 8;
                }
            double decoded = got[y * d.chroma_stride + 2 * x];
            if (depth == Depth::both) decoded = (decoded + got[y * d.chroma_stride + 2 * x + 1]) / 2;
            long error = std::lround(std::fabs(decoded - value));
            (smooth ? errors.inside : errors.edge)[size_t(error > 255 ? 255 : error)]++;
        }
}

}  // namespace pattern
