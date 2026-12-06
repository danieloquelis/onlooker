// The encoder's output as the video channel carries it: units separated by
// start codes (Annex B of H.264 and HEVC). PROTOCOL.md, "Video channel".
//
// Portable: the decoder backends use it, and it is tested on any host.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace onlooker::video {

struct Unit {
    const uint8_t* data = nullptr;   // the unit's header byte first, no start code
    size_t size = 0;
};

// The units between start codes (0 0 1, with any number of zeros before it).
// Zeros at the end of a unit belong to the next start code and are left out.
// Bytes before the first start code are not a unit.
std::vector<Unit> split_units(const uint8_t* data, size_t size);

// The unit's type, from its first byte. `codec` is ONLOOKER_CODEC_H264 or
// ONLOOKER_CODEC_HEVC.
int unit_type(int codec, uint8_t first);

// Stream settings: H.264 types 7 and 8 (SPS, PPS); HEVC 32, 33, 34 (VPS, SPS,
// PPS). Together they describe the stream; a key frame carries them in front.
bool is_parameter_set(int codec, int type);

// Picture data: H.264 types 1 to 5; HEVC types 0 to 31. Everything else
// (supplemental information, delimiters) is not needed to decode.
bool is_picture(int codec, int type);

// The parameter set types a decoder needs, in the order it wants them.
std::vector<int> parameter_set_types(int codec);

}  // namespace onlooker::video
