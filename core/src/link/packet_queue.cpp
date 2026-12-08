#include "link.hpp"

namespace onlooker::link {

bool PacketQueue::push(int kind, const uint8_t* data, size_t size) {
    bool restarts = kind != ONLOOKER_VIDEO_FRAME;
    if ((waiting_for_key_ && !restarts) || packets_.size() >= limit_) {
        waiting_for_key_ = true;
        dropped++;
        return false;
    }
    waiting_for_key_ = false;
    packets_.emplace_back(data, data + size);
    return true;
}

bool PacketQueue::pop(std::vector<uint8_t>& out) {
    if (packets_.empty()) return false;
    out = std::move(packets_.front());
    packets_.pop_front();
    return true;
}

}  // namespace onlooker::link
