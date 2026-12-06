// No decoder backend on this OS.

#include "decoder.hpp"

namespace onlooker::video {

std::unique_ptr<Decoder> make_decoder() { return nullptr; }
void release_native(void*) {}
bool map_native(void*, FramePlanes&) { return false; }
void unmap_native(void*) {}

}  // namespace onlooker::video
