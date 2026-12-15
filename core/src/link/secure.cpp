#include "secure.hpp"

#include <cstring>

#if defined(__APPLE__) || defined(__ANDROID__)
#include <cstdlib>   // arc4random_buf
#else
#include <sys/random.h>
#endif

extern "C" {
#include "../../third_party/monocypher/monocypher.h"
}

namespace onlooker::link {

namespace {

void put64(uint8_t* p, uint64_t v) {
    for (int i = 0; i < 8; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}
uint64_t get64(const uint8_t* p) {
    uint64_t v = 0;
    for (int i = 0; i < 8; i++) v |= static_cast<uint64_t>(p[i]) << (8 * i);
    return v;
}
void put32(uint8_t* p, uint32_t v) {
    for (int i = 0; i < 4; i++) p[i] = static_cast<uint8_t>(v >> (8 * i));
}

void derive(std::string_view k, const char* label, Key& out) {
    crypto_blake2b_keyed(out.data(), out.size(), reinterpret_cast<const uint8_t*>(k.data()), k.size(),
                         reinterpret_cast<const uint8_t*>(label), std::strlen(label));
}

// A stream record's nonce: the connection's prefix, then the record's number.
void stream_nonce(const uint8_t* prefix, uint64_t count, uint8_t* nonce) {
    std::memcpy(nonce, prefix, kStreamPrefixSize);
    put64(nonce + kStreamPrefixSize, count);
}

}  // namespace

Keys derive_keys(std::string_view k) {
    Keys keys;
    // Keyed BLAKE2b takes a key of at most 64 bytes; the QR's is 16 characters.
    if (k.empty() || k.size() > 64) return keys;
    derive(k, "onlooker 1 control headset", keys.headset_control);
    derive(k, "onlooker 1 control phone", keys.phone_control);
    derive(k, "onlooker 1 video", keys.video);
    keys.valid = true;
    return keys;
}

void random_bytes(void* out, size_t size) {
#if defined(__APPLE__) || defined(__ANDROID__)
    arc4random_buf(out, size);
#else
    auto* p = static_cast<uint8_t*>(out);
    while (size > 0) {
        ssize_t n = getrandom(p, size, 0);
        if (n <= 0) continue;
        p += n;
        size -= static_cast<size_t>(n);
    }
#endif
}

uint64_t random_u64() {
    uint64_t v;
    random_bytes(&v, sizeof v);
    return v;
}

std::string sid_text(uint64_t sid) {
    static const char digits[] = "0123456789abcdef";
    std::string s(16, '0');
    for (int i = 15; i >= 0; i--, sid >>= 4) s[static_cast<size_t>(i)] = digits[sid & 15];
    return s;
}

size_t seal_datagram(const Key& key, uint64_t sid, uint64_t count, const char* message, size_t size, uint8_t* out,
                     size_t capacity) {
    size_t total = kDatagramOverhead + size;
    if (capacity < total) return 0;
    std::memcpy(out, "OLC1", 4);
    uint8_t* nonce = out + 4;
    random_bytes(nonce, kNonceSize);
    uint8_t* body = nonce + kNonceSize;
    put64(body, sid);
    put64(body + 8, count);
    std::memcpy(body + kEnvelopeSize, message, size);
    size_t plain = kEnvelopeSize + size;
    crypto_aead_lock(body, body + plain, key.data(), nonce, nullptr, 0, body, plain);
    return total;
}

bool open_datagram(const Key& key, const uint8_t* data, size_t size, uint64_t& sid, uint64_t& count,
                   std::string& message) {
    if (size < kDatagramOverhead || std::memcmp(data, "OLC1", 4) != 0) return false;
    const uint8_t* nonce = data + 4;
    const uint8_t* body = nonce + kNonceSize;
    size_t plain = size - 4 - kNonceSize - kTagSize;
    std::vector<uint8_t> out(plain);
    if (crypto_aead_unlock(out.data(), body + plain, key.data(), nonce, nullptr, 0, body, plain) != 0) return false;
    sid = get64(out.data());
    count = get64(out.data() + 8);
    message.assign(reinterpret_cast<const char*>(out.data()) + kEnvelopeSize, plain - kEnvelopeSize);
    return true;
}

Replay::Verdict Replay::check(uint64_t sid, uint64_t count) {
    if (known_ && sid == sid_) {
        if (count > top_) {
            uint64_t shift = count - top_;
            seen_ = shift >= 64 ? 0 : seen_ << shift;
            seen_ |= 1;
            top_ = count;
            return Verdict::Same;
        }
        uint64_t behind = top_ - count;
        if (behind >= 64 || (seen_ >> behind) & 1) return Verdict::Drop;
        seen_ |= uint64_t{1} << behind;
        return Verdict::Same;
    }
    for (int i = 0; i < retired_count_; i++)
        if (retired_[static_cast<size_t>(i)] == sid) return Verdict::Drop;
    if (known_) {
        // The peer's app started again: its old sid must not come back.
        if (retired_count_ < kRetired) retired_count_++;
        for (int i = retired_count_ - 1; i > 0; i--) retired_[static_cast<size_t>(i)] = retired_[static_cast<size_t>(i - 1)];
        retired_[0] = sid_;
    }
    known_ = true;
    sid_ = sid;
    top_ = count;
    seen_ = 1;
    return Verdict::NewSid;
}

void StreamSealer::start(const Key& key, std::vector<uint8_t>& out) {
    key_ = key;
    random_bytes(prefix_, sizeof prefix_);
    count_ = 0;
    out.resize(kStreamStartSize);
    std::memcpy(out.data(), "OLS1", 4);
    std::memcpy(out.data() + 4, prefix_, kStreamPrefixSize);
}

void StreamSealer::seal(const uint8_t* packet, size_t size, std::vector<uint8_t>& out) {
    out.resize(kRecordLengthSize + size + kTagSize);
    put32(out.data(), static_cast<uint32_t>(size));
    uint8_t nonce[kNonceSize];
    stream_nonce(prefix_, count_++, nonce);
    uint8_t* body = out.data() + kRecordLengthSize;
    crypto_aead_lock(body, body + size, key_.data(), nonce, nullptr, 0, packet, size);
}

bool StreamOpener::start(const Key& key, const uint8_t* start) {
    if (std::memcmp(start, "OLS1", 4) != 0) return false;
    key_ = key;
    std::memcpy(prefix_, start + 4, kStreamPrefixSize);
    count_ = 0;
    return true;
}

bool StreamOpener::open(const uint8_t* record, size_t size, std::vector<uint8_t>& out) {
    if (size < kTagSize) return false;
    size_t plain = size - kTagSize;
    out.resize(plain);
    uint8_t nonce[kNonceSize];
    stream_nonce(prefix_, count_++, nonce);
    return crypto_aead_unlock(out.data(), record + plain, key_.data(), nonce, nullptr, 0, record, plain) == 0;
}

}  // namespace onlooker::link
