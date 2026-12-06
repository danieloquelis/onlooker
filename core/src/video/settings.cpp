#include "encoder.hpp"
#include "onlooker/onlooker.h"

namespace onlooker::video {

bool settings_valid(const EncoderSettings& s) {
    return (s.codec == ONLOOKER_CODEC_H264 || s.codec == ONLOOKER_CODEC_HEVC) && packed_size_valid(s.width, s.height) &&
           s.fps > 0 && s.bitrate > 0;
}

}  // namespace onlooker::video
