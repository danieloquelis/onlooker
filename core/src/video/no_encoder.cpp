// No encoder backend on this OS.

#include "encoder.hpp"

namespace onlooker::video {

std::unique_ptr<Encoder> make_encoder(const EncoderSettings&, std::string& error) {
    error = "no video encoder on this platform";
    return nullptr;
}

}  // namespace onlooker::video
