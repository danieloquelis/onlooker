#include "annexb.hpp"

#include "onlooker/onlooker.h"

namespace onlooker::video {

std::vector<Unit> split_units(const uint8_t* data, size_t size) {
    std::vector<Unit> units;
    if (!data) return units;
    size_t start = 0;
    bool open = false;
    size_t i = 0;
    auto close = [&](size_t end) {
        while (end > start && data[end - 1] == 0) end--;
        if (end > start) units.push_back({data + start, end - start});
    };
    while (i + 2 < size) {
        if (data[i] == 0 && data[i + 1] == 0 && data[i + 2] == 1) {
            if (open) close(i);
            start = i + 3;
            open = true;
            i += 3;
        } else {
            i++;
        }
    }
    if (open && start < size) units.push_back({data + start, size - start});
    return units;
}

int unit_type(int codec, uint8_t first) {
    return codec == ONLOOKER_CODEC_HEVC ? (first >> 1) & 0x3f : first & 0x1f;
}

bool is_parameter_set(int codec, int type) {
    return codec == ONLOOKER_CODEC_HEVC ? type >= 32 && type <= 34 : type == 7 || type == 8;
}

bool is_picture(int codec, int type) {
    return codec == ONLOOKER_CODEC_HEVC ? type >= 0 && type < 32 : type >= 1 && type <= 5;
}

std::vector<int> parameter_set_types(int codec) {
    if (codec == ONLOOKER_CODEC_HEVC) return {32, 33, 34};
    return {7, 8};
}

}  // namespace onlooker::video
