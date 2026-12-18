// The link's encryption: PROTOCOL.md, "Version 2". Keys made from the QR's
// `k`, the sealed control datagram, the sealed video stream, and the check
// that drops a datagram seen before.
//
// The framing is here. The cipher (ChaCha20-Poly1305 and HKDF-SHA512) is an
// onlooker_cipher: the core's own, from Monocypher (cipher_monocypher.cpp),
// or one the wrapper hands in from its platform's encryption.
#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "onlooker/onlooker.h"

namespace onlooker::link {

constexpr size_t kKeySize = ONLOOKER_CIPHER_KEY_SIZE;
constexpr size_t kNonceSize = ONLOOKER_CIPHER_NONCE_SIZE;
constexpr size_t kTagSize = ONLOOKER_CIPHER_TAG_SIZE;
constexpr size_t kMarkerSize = 4;
// What a video connection opens with, in the clear: its marker, then random
// bytes that its key is made with.
constexpr size_t kStreamSaltSize = 16;
constexpr size_t kStreamStartSize = kMarkerSize + kStreamSaltSize;
constexpr size_t kRecordLengthSize = 4;
// Inside the encryption, in front of the message: the sender's sid and its count.
constexpr size_t kEnvelopeSize = 16;
constexpr size_t kDatagramOverhead = kMarkerSize + kNonceSize + kEnvelopeSize + kTagSize;

using Key = std::array<uint8_t, kKeySize>;

// The core's own cipher. Null where the core is built without one
// (ONLOOKER_BUILTIN_CIPHER off).
const onlooker_cipher* builtin_cipher();

// The cipher a link uses. A copy of what the caller handed in, or of the
// core's own.
class Cipher {
public:
    Cipher() = default;
    // `given` null: the core's own.
    explicit Cipher(const onlooker_cipher* given);
    // False if there is none, or one of its functions is missing.
    bool valid() const { return cipher_.seal && cipher_.open && cipher_.derive; }

    // `plain` and `sealed` may be the same buffer. `tag` gets kTagSize bytes.
    bool seal(const Key& key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size, const uint8_t* plain,
              size_t size, uint8_t* sealed, uint8_t* tag) const;
    // False if it does not open: another key, or changed on the way.
    bool open(const Key& key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size, const uint8_t* sealed,
              size_t size, const uint8_t* tag, uint8_t* plain) const;
    // A key from the QR's `k` and what it is for (PROTOCOL.md, "Keys and the cipher").
    bool derive(std::string_view k, std::string_view info, Key& out) const;

private:
    onlooker_cipher cipher_{};
};

struct Keys {
    bool valid = false;
    Key headset_control{};   // control, headset to phone
    Key phone_control{};     // control, phone to headset
    std::string k;           // each video connection makes its own key from it
};

// From the QR's `k`. Invalid if `k` is empty or the cipher fails.
Keys derive_keys(const Cipher& cipher, std::string_view k);

// From the system's source of random numbers.
void random_bytes(void* out, size_t size);
uint64_t random_u64();

// A sid as the protocol writes it: 16 hex characters.
std::string sid_text(uint64_t sid);

// A sealed control datagram. Returns its size, or 0 if `capacity` is short
// or the cipher fails.
size_t seal_datagram(const Cipher& cipher, const Key& key, uint64_t sid, uint64_t count, const char* message,
                     size_t size, uint8_t* out, size_t capacity);
// False if it is not a version 2 datagram or does not open with `key`.
bool open_datagram(const Cipher& cipher, const Key& key, const uint8_t* data, size_t size, uint64_t& sid,
                   uint64_t& count, std::string& message);
// A datagram of an older version: version 0's JSON in the clear, or a
// version 1 datagram.
bool is_older_version(const uint8_t* data, size_t size);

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
    // A new connection: fresh random bytes and the key made with them.
    // `out` gets the 20 bytes that open the connection. False if the
    // cipher fails.
    bool start(const Cipher& cipher, const Keys& keys, std::vector<uint8_t>& out);
    // One packet as a record: length, the packet encrypted, the tag.
    bool seal(const uint8_t* packet, size_t size, std::vector<uint8_t>& out);

private:
    Cipher cipher_;
    Key key_{};
    uint64_t count_ = 0;
};

// The receiving side.
class StreamOpener {
public:
    // False if `start` is not 20 bytes beginning "OLS2", or the cipher fails.
    bool start(const Cipher& cipher, const Keys& keys, const uint8_t* start);
    // `record`: the encrypted packet and its tag, without the length.
    // False if it does not open; `out` then holds nothing useful.
    bool open(const uint8_t* record, size_t size, std::vector<uint8_t>& out);

private:
    Cipher cipher_;
    Key key_{};
    uint64_t count_ = 0;
};

}  // namespace onlooker::link
