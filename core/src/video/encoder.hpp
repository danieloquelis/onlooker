// The video encoder, behind one interface. One backend per OS, compiled only
// there (DESIGN.md, "What the core must not depend on"):
//
//   android/mediacodec_encoder.cpp   the NDK's AMediaCodec
//   no_encoder.cpp                   everywhere else: make_encoder gives null
//
// It takes packed frames (packed.hpp) and gives packets ready to send: the
// 24-byte header of PROTOCOL.md, then the encoder's output as it comes.
//
// Not thread-safe: one thread at a time, which may both submit and take
// packets.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "packed.hpp"

namespace onlooker::video {

struct EncoderSettings {
    int codec = 0;     // ONLOOKER_CODEC_H264 or ONLOOKER_CODEC_HEVC
    int width = 0;     // of the picture: the encoded frame is width by 2 * height
    int height = 0;
    int fps = 0;       // frames a second the caller means to submit
    int bitrate = 0;   // bits a second
    bool distances = false;   // the packed frames carry distances: every header says so
};

struct EncoderInfo {
    std::string name;            // the encoder the OS gave, e.g. c2.qti.hevc.encoder
    bool full_settings = false;  // false if it refused the extra settings and runs on the plain ones
    int color_format = 0;        // the backend's input format code
    PlaneLayout layout;          // where it wants each plane
    uint64_t submitted = 0;      // frames taken in
    uint64_t dropped = 0;        // frames refused because the encoder had no room
    uint64_t encoded = 0;        // frames out (not counting stream settings)
    uint64_t key_frames = 0;
    uint64_t bytes = 0;          // payload bytes out
};

enum class Submit { Taken, NoRoom, Failed };
enum class Take { Packet, Nothing, Failed };

class Encoder {
public:
    virtual ~Encoder() = default;
    // Hands in one packed frame of the settings' size, with the two times
    // its packet's header will carry (phone clock): the moment its content
    // stands for, and the time of the phone pose it was drawn from. Never
    // waits: NoRoom if the encoder has no free input buffer, and the frame
    // is left out. Failed means the encoder is broken; make a new one.
    virtual Submit submit(const uint8_t* packed, double timestamp, double pose_time) = 0;
    // The next packet, header included, waiting up to `wait` seconds for one.
    // `data` stays valid until the next call on this encoder.
    virtual Take next_packet(double wait, const uint8_t*& data, size_t& size) = 0;
    virtual EncoderInfo info() const = 0;
};

// Null where this OS has no encoder backend, or when the OS has no encoder
// for these settings; `error` then says why.
std::unique_ptr<Encoder> make_encoder(const EncoderSettings& settings, std::string& error);

// Settings an encoder could be made with: codec known, size packed_size_valid,
// fps and bitrate positive.
bool settings_valid(const EncoderSettings& settings);

}  // namespace onlooker::video
