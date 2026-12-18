import COnlooker
import CryptoKit
import Foundation

/// What encrypts a link (`onlooker_cipher`; PROTOCOL.md, "Keys and the
/// cipher"). The protocol around it is the core's; only the three functions
/// of the cipher come from here.
public enum LinkCipher: Sendable {
    /// Apple's own, from CryptoKit: ChaCha20-Poly1305 and HKDF with SHA-512.
    /// What the iPhone app uses, so that it holds no encryption code of its
    /// own.
    case system
    /// The core's own, from Monocypher: what a headset uses. Only in a core
    /// built with it, which the one for iOS is not; making a link with it
    /// there throws `unsupported`.
    case builtin

    /// Calls `body` with the cipher as the core takes it: nil for the
    /// core's own. The core copies it before `body` returns.
    func withCipher<T>(_ body: (UnsafePointer<onlooker_cipher>?) throws -> T) rethrows -> T {
        switch self {
        case .builtin:
            return try body(nil)
        case .system:
            var cipher = SystemCipher.cipher
            return try body(&cipher)
        }
    }
}

/// CryptoKit behind the core's three functions. Each returns 0 when done.
/// They keep nothing between calls, so any thread may call them.
///
/// The core hands them no null pointer. One that came anyway is refused
/// here: CryptoKit stops the app on an empty buffer that has no address.
private enum SystemCipher {
    static var cipher: onlooker_cipher {
        onlooker_cipher(
            context: nil,
            seal: { _, key, nonce, aad, aadSize, plain, size, sealed, tag in
                guard let key, let nonce, let aad, let plain, let sealed, let tag else { return 1 }
                do {
                    let box = try ChaChaPoly.seal(
                        bytes(plain, size), using: SymmetricKey(data: bytes(key, keySize)),
                        nonce: ChaChaPoly.Nonce(data: bytes(nonce, nonceSize)),
                        authenticating: bytes(aad, aadSize))
                    // CryptoKit made its own copy, so `sealed` may be `plain`.
                    box.ciphertext.copyBytes(to: sealed, count: size)
                    box.tag.copyBytes(to: tag, count: tagSize)
                    return 0
                } catch {
                    return 1
                }
            },
            open: { _, key, nonce, aad, aadSize, sealed, size, tag, plain in
                guard let key, let nonce, let aad, let sealed, let tag, let plain else { return 1 }
                do {
                    let box = try ChaChaPoly.SealedBox(
                        nonce: ChaChaPoly.Nonce(data: bytes(nonce, nonceSize)),
                        ciphertext: bytes(sealed, size), tag: bytes(tag, tagSize))
                    let opened = try ChaChaPoly.open(
                        box, using: SymmetricKey(data: bytes(key, keySize)), authenticating: bytes(aad, aadSize))
                    opened.copyBytes(to: plain, count: size)
                    return 0
                } catch {
                    return 1
                }
            },
            derive: { _, key, keySize, salt, saltSize, info, infoSize, out, outSize in
                guard let key, let salt, let info, let out else { return 1 }
                let derived = HKDF<SHA512>.deriveKey(
                    inputKeyMaterial: SymmetricKey(data: bytes(key, keySize)),
                    salt: bytes(salt, saltSize), info: bytes(info, infoSize), outputByteCount: outSize)
                derived.withUnsafeBytes { UnsafeMutableRawBufferPointer(start: out, count: outSize).copyMemory(from: $0) }
                return 0
            })
    }
}

private let keySize = Int(ONLOOKER_CIPHER_KEY_SIZE)
private let nonceSize = Int(ONLOOKER_CIPHER_NONCE_SIZE)
private let tagSize = Int(ONLOOKER_CIPHER_TAG_SIZE)

private func bytes(_ start: UnsafePointer<UInt8>, _ count: Int) -> UnsafeRawBufferPointer {
    UnsafeRawBufferPointer(start: start, count: count)
}
