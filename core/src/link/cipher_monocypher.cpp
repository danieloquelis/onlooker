// The core's own cipher: ChaCha20-Poly1305 as in RFC 8439 and HKDF with
// SHA-512, both from Monocypher (third_party/monocypher). Left out of a
// build with ONLOOKER_BUILTIN_CIPHER off, where the wrapper hands in its
// platform's (cipher_none.cpp).

#include "secure.hpp"

extern "C" {
#include "../../third_party/monocypher/monocypher-ed25519.h"
#include "../../third_party/monocypher/monocypher.h"
}

namespace onlooker::link {

namespace {

int seal(void*, const uint8_t* key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size, const uint8_t* plain,
         size_t size, uint8_t* sealed, uint8_t* tag) {
    // Monocypher's stream of messages, of which the first is RFC 8439's.
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, key, nonce);
    crypto_aead_write(&ctx, sealed, tag, aad, aad_size, plain, size);
    crypto_wipe(&ctx, sizeof ctx);
    return 0;
}

int open(void*, const uint8_t* key, const uint8_t* nonce, const uint8_t* aad, size_t aad_size, const uint8_t* sealed,
         size_t size, const uint8_t* tag, uint8_t* plain) {
    crypto_aead_ctx ctx;
    crypto_aead_init_ietf(&ctx, key, nonce);
    int result = crypto_aead_read(&ctx, plain, tag, aad, aad_size, sealed, size);
    crypto_wipe(&ctx, sizeof ctx);
    return result;
}

int derive(void*, const uint8_t* key, size_t key_size, const uint8_t* salt, size_t salt_size, const uint8_t* info,
           size_t info_size, uint8_t* out, size_t out_size) {
    crypto_sha512_hkdf(out, out_size, key, key_size, salt, salt_size, info, info_size);
    return 0;
}

}  // namespace

const onlooker_cipher* builtin_cipher() {
    static const onlooker_cipher cipher{nullptr, seal, open, derive};
    return &cipher;
}

}  // namespace onlooker::link
