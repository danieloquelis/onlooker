// The video decoder, behind one interface. One backend per OS, compiled only
// there (DESIGN.md, "What the core must not depend on"):
//
//   apple/videotoolbox_decoder.cpp   VideoToolbox, iOS and macOS
//   android/mediacodec_decoder.cpp   the NDK's AMediaCodec
//   no_decoder.cpp                   everywhere else: make_decoder gives null
//
// Not thread-safe: one thread at a time.
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

namespace onlooker::video {

// A decoded frame: `width` by `height` is the whole frame, twice the
// picture's height. `native` is the backend's image, with one reference held
// for whoever has the frame (Apple: a CVPixelBufferRef in
// 420YpCbCr8BiPlanarVideoRange; Android: the backend's own copy, read with
// map_native).
struct DecodedFrame {
    double timestamp = 0;   // as the packet header gave it
    int width = 0;
    int height = 0;
    void* native = nullptr;
    bool distances = false;   // the packet's header said the frame carries distances
};

struct DecoderStats {
    uint64_t packets = 0;    // handed in
    uint64_t decoded = 0;    // frames out
    uint64_t failed = 0;     // pictures the decoder could not decode
    uint64_t dropped = 0;    // decoded frames not taken in time (tuning::kDecodedKept)
    uint64_t sessions = 0;   // decoder sessions started: one, plus one per change of stream settings
};

// The bytes of a decoded frame, readable between map and unmap.
struct FramePlanes {
    const uint8_t* luma = nullptr;
    size_t luma_stride = 0;
    const uint8_t* chroma = nullptr;   // blue and red taking turns, half width, half height
    size_t chroma_stride = 0;
    int width = 0;
    int height = 0;
};

class Decoder {
public:
    virtual ~Decoder() = default;
    // The picture's size, as the packet's header says it, before each
    // decode. A backend that reads the size from the stream leaves it.
    virtual void picture_size(int /*width*/, int /*height*/) {}
    // One packet's payload. Decodes it before returning; every frame must be
    // decoded, in order, because each builds on the one before. True if it
    // gave a frame. `distances` is the header's word on the frame, handed
    // on with it.
    virtual bool decode(int codec, const uint8_t* payload, size_t size, double timestamp, bool distances) = 0;
    // The oldest frame not yet taken. The caller then owns its reference.
    virtual bool next_frame(DecodedFrame& frame) = 0;
    virtual DecoderStats stats() const = 0;
};

// Null where this OS has no decoder backend.
std::unique_ptr<Decoder> make_decoder();

// For a frame's `native`: give up the reference, or read the bytes.
void release_native(void* native);
bool map_native(void* native, FramePlanes& planes);
void unmap_native(void* native);

}  // namespace onlooker::video
