#include "secure.hpp"

#include <cstring>

#if defined(__APPLE__) || defined(__ANDROID__)
#include <cstdlib>   // arc4random_buf
#else
#include <sys/random.h>
#endif

namespace onlooker::link {

namespace {

constexpr char kDatagramMarker[] = "OLC2";
constexpr char kStreamMarker[] = "OLS2";
// What the keys are made with, beside `k` (PROTOCOL.md, "Keys and the cipher").
constexpr std::string_view kSalt = "onlooker 2";
constexpr std::string_view kHeadsetControl = "control headset";
constexpr std::string_view kPhoneControl = "control phone";
constexpr std::string_view kVideo = "video";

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

const uint8_t* bytes(std::string_view text) { return reinterpret_cast<const uint8_t*>(text.data()); }

// A video connection's key: from `k` and the connection's random bytes.
bool stream_key(const Cipher& cipher, const Keys& keys, const uint8_t* salt, Key& out) {
    std::string info(kVideo);
    info.append(reinterpret_cast<const char*>(salt), kStreamSaltSize);
    return keys.valid && cipher.derive(keys.k, info, out);
}

// A record's nonce: its number in the connection. The key is the
// connection's own, so the number alone never comes twice under one key.
void stream_nonce(uint64_t count, uint8_t* nonce) {
    put64(nonce, count);
    std::memset(nonce + 8, 0, kNonceSize - 8);
}

}  // namespace

Cipher::Cipher(const onlooker_cipher* given) {
    if (!given) given = builtin_cipher();
    if (given) cipher_ = *given;
}

bool Cipher::seal(const Key& key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size, const uint8_t* plain,
                  size_t size, uint8_t* sealed, uint8_t* tag) const {
    return cipher_.seal && cipher_.seal(cipher_.context, key.data(), nonce, aad, aad_size, plain, size, sealed, tag) == 0;
}

bool Cipher::open(const Key& key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size, const uint8_t* sealed,
                  size_t size, const uint8_t* tag, uint8_t* plain) const {
    return cipher_.open && cipher_.open(cipher_.context, key.data(), nonce, aad, aad_size, sealed, size, tag, plain) == 0;
}

bool Cipher::derive(std::string_view k, std::string_view info, Key& out) const {
    return cipher_.derive && cipher_.derive(cipher_.context, bytes(k), k.size(), bytes(kSalt), kSalt.size(), bytes(info),
                                            info.size(), out.data(), out.size()) == 0;
}

Keys derive_keys(const Cipher& cipher, std::string_view k) {
    Keys keys;
    if (k.empty()) return keys;
    if (!cipher.derive(k, kHeadsetControl, keys.headset_control) || !cipher.derive(k, kPhoneControl, keys.phone_control))
        return keys;
    keys.k = std::string(k);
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

size_t seal_datagram(const Cipher& cipher, const Key& key, uint64_t sid, uint64_t count, const char* message,
                     size_t size, uint8_t* out, size_t capacity) {
    size_t total = kDatagramOverhead + size;
    if (capacity < total) return 0;
    std::memcpy(out, kDatagramMarker, kMarkerSize);
    uint8_t* nonce = out + kMarkerSize;
    random_bytes(nonce, kNonceSize);
    uint8_t* body = nonce + kNonceSize;
    put64(body, sid);
    put64(body + 8, count);
    std::memcpy(body + kEnvelopeSize, message, size);
    size_t plain = kEnvelopeSize + size;
    // The marker is signed with the message, not encrypted.
    return cipher.seal(key, nonce, out, kMarkerSize, body, plain, body, body + plain) ? total : 0;
}

bool open_datagram(const Cipher& cipher, const Key& key, const uint8_t* data, size_t size, uint64_t& sid,
                   uint64_t& count, std::string& message) {
    if (size < kDatagramOverhead || std::memcmp(data, kDatagramMarker, kMarkerSize) != 0) return false;
    const uint8_t* nonce = data + kMarkerSize;
    const uint8_t* body = nonce + kNonceSize;
    size_t plain = size - kMarkerSize - kNonceSize - kTagSize;
    std::vector<uint8_t> out(plain);
    if (!cipher.open(key, nonce, data, kMarkerSize, body, plain, body + plain, out.data())) return false;
    sid = get64(out.data());
    count = get64(out.data() + 8);
    message.assign(reinterpret_cast<const char*>(out.data()) + kEnvelopeSize, plain - kEnvelopeSize);
    return true;
}

bool is_older_version(const uint8_t* data, size_t size) {
    if (size > 0 && data[0] == '{') return true;                      // version 0
    return size >= kMarkerSize && std::memcmp(data, "OLC1", kMarkerSize) == 0;   // version 1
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

bool StreamSealer::start(const Cipher& cipher, const Keys& keys, std::vector<uint8_t>& out) {
    out.resize(kStreamStartSize);
    std::memcpy(out.data(), kStreamMarker, kMarkerSize);
    uint8_t* salt = out.data() + kMarkerSize;
    random_bytes(salt, kStreamSaltSize);
    cipher_ = cipher;
    count_ = 0;
    return stream_key(cipher, keys, salt, key_);
}

bool StreamSealer::seal(const uint8_t* packet, size_t size, std::vector<uint8_t>& out) {
    out.resize(kRecordLengthSize + size + kTagSize);
    put32(out.data(), static_cast<uint32_t>(size));
    uint8_t nonce[kNonceSize];
    stream_nonce(count_++, nonce);
    uint8_t* body = out.data() + kRecordLengthSize;
    // The length is signed with the packet, not encrypted.
    return cipher_.seal(key_, nonce, out.data(), kRecordLengthSize, packet, size, body, body + size);
}

bool StreamOpener::start(const Cipher& cipher, const Keys& keys, const uint8_t* start) {
    if (std::memcmp(start, kStreamMarker, kMarkerSize) != 0) return false;
    cipher_ = cipher;
    count_ = 0;
    return stream_key(cipher, keys, start + kMarkerSize, key_);
}

bool StreamOpener::open(const uint8_t* record, size_t size, std::vector<uint8_t>& out) {
    if (size < kTagSize) return false;
    size_t plain = size - kTagSize;
    out.resize(plain);
    uint8_t length[kRecordLengthSize];
    put32(length, static_cast<uint32_t>(plain));
    uint8_t nonce[kNonceSize];
    stream_nonce(count_++, nonce);
    return cipher_.open(key_, nonce, length, kRecordLengthSize, record, plain, record + plain, out.data());
}

}  // namespace onlooker::link
