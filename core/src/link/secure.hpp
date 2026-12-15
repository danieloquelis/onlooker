// The link's encryption: PROTOCOL.md, "Version 1". Keys made from the QR's
// `k`, the sealed control datagram, the sealed video stream, and the check
// that drops a datagram seen before.
//
// The cipher is XChaCha20-Poly1305 and the key making keyed BLAKE2b, both
// from Monocypher (third_party/monocypher).
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace onlooker::link {

constexpr size_t kKeySize = 32;
constexpr size_t kNonceSize = 24;
constexpr size_t kTagSize = 16;
constexpr size_t kStreamPrefixSize = 16;
constexpr size_t kStreamStartSize = 4 + kStreamPrefixSize;   // "OLS1" and the prefix
constexpr size_t kRecordLengthSize = 4;
// Inside the encryption, in front of the message: the sender's sid and its count.
constexpr size_t kEnvelopeSize = 16;
constexpr size_t kDatagramOverhead = 4 + kNonceSize + kEnvelopeSize + kTagSize;

using Key = std::array<uint8_t, kKeySize>;

struct Keys {
    bool valid = false;
    Key headset_control{};   // control, headset to phone
    Key phone_control{};     // control, phone to headset
    Key video{};             // the video channel
};

// From the QR's `k`. Invalid if `k` is empty.
Keys derive_keys(std::string_view k);

// From the system's source of random numbers.
void random_bytes(void* out, size_t size);
uint64_t random_u64();

// A sid as the protocol writes it: 16 hex characters.
std::string sid_text(uint64_t sid);

// A sealed control datagram. Returns its size, or 0 if `capacity` is short.
size_t seal_datagram(const Key& key, uint64_t sid, uint64_t count, const char* message, size_t size, uint8_t* out,
                     size_t capacity);
// False if it is not a version 1 datagram or does not open with `key`.
bool open_datagram(const Key& key, const uint8_t* data, size_t size, uint64_t& sid, uint64_t& count,
                   std::string& message);
// A version 0 message: JSON in the clear.
inline bool is_version0(const uint8_t* data, size_t size) { return size > 0 && data[0] == '{'; }

// Drops what was seen before. One for each peer. PROTOCOL.md: a datagram
// whose count, for its sid, was seen already or is more than 64 behind the
// highest is dropped; so is one from a sid that has been replaced.
class Replay {
public:
    enum class Verdict { Drop, Same, NewSid };
    Verdict check(uint64_t sid, uint64_t count);
    void forget() { known_ = false; }

private:
    static constexpr int kRetired = 8;
    bool known_ = false;
    uint64_t sid_ = 0, top_ = 0, seen_ = 0;   // bit i: top_ - i was seen
    std::array<uint64_t, kRetired> retired_{};
    int retired_count_ = 0;
};

// The sending side of the video channel.
class StreamSealer {
public:
    // A fresh prefix; `out` gets the 20 bytes that open the connection.
    void start(const Key& key, std::vector<uint8_t>& out);
    // One packet as a record: length, the packet encrypted, the tag.
    void seal(const uint8_t* packet, size_t size, std::vector<uint8_t>& out);

private:
    Key key_{};
    uint8_t prefix_[kStreamPrefixSize]{};
    uint64_t count_ = 0;
};

// The receiving side.
class StreamOpener {
public:
    // False if `start` is not 20 bytes beginning "OLS1".
    bool start(const Key& key, const uint8_t* start);
    // `record`: the encrypted packet and its tag, without the length.
    // False if it does not open; `out` then holds nothing useful.
    bool open(const uint8_t* record, size_t size, std::vector<uint8_t>& out);

private:
    Key key_{};
    uint8_t prefix_[kStreamPrefixSize]{};
    uint64_t count_ = 0;
};

}  // namespace onlooker::link
