import COnlooker
import Foundation
import Testing
@testable import OnlookerCore

private func hex(_ text: String) -> [UInt8] {
    var out: [UInt8] = []
    var rest = Substring(text)
    while rest.count >= 2 {
        out.append(UInt8(rest.prefix(2), radix: 16)!)
        rest = rest.dropFirst(2)
    }
    return out
}

/// A cipher's three functions, called as the core calls them.
private extension LinkCipher {
    /// The core's own is asked for by name here: a link gets it as nil.
    func functions() -> onlooker_cipher {
        withCipher { $0?.pointee ?? onlooker_cipher_builtin().pointee }
    }

    func seal(key: [UInt8], nonce: [UInt8], aad: [UInt8], plain: [UInt8]) -> (sealed: [UInt8], tag: [UInt8])? {
        var sealed = [UInt8](repeating: 0, count: plain.count), tag = [UInt8](repeating: 0, count: 16)
        let cipher = functions()
        return cipher.seal(cipher.context, key, nonce, aad, aad.count, plain, plain.count, &sealed, &tag) == 0
            ? (sealed, tag) : nil
    }

    func open(key: [UInt8], nonce: [UInt8], aad: [UInt8], sealed: [UInt8], tag: [UInt8]) -> [UInt8]? {
        var plain = [UInt8](repeating: 0, count: sealed.count)
        let cipher = functions()
        return cipher.open(cipher.context, key, nonce, aad, aad.count, sealed, sealed.count, tag, &plain) == 0
            ? plain : nil
    }

    func derive(key: [UInt8], salt: [UInt8], info: [UInt8], count: Int) -> [UInt8]? {
        var out = [UInt8](repeating: 0, count: count)
        let cipher = functions()
        return cipher.derive(cipher.context, key, key.count, salt, salt.count, info, info.count, &out, count) == 0
            ? out : nil
    }
}

private func random(_ count: Int) -> [UInt8] { (0..<count).map { _ in UInt8.random(in: 0...255) } }

/// Apple's cipher and the core's own are the same cipher: each against the
/// standards' examples, and each opening what the other sealed.
@Suite struct LinkCipherTests {
    static let both: [LinkCipher] = [.system, .builtin]

    /// RFC 8439, 2.8.2.
    @Test(arguments: both) func sealsAsTheStandardSays(cipher: LinkCipher) throws {
        let key = hex("808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f")
        let nonce = hex("070000004041424344454647"), aad = hex("50515253c0c1c2c3c4c5c6c7")
        let plain = Array("Ladies and Gentlemen of the class of '99: If I could offer you only one tip for the future, sunscreen would be it.".utf8)
        let made = try #require(cipher.seal(key: key, nonce: nonce, aad: aad, plain: plain))
        #expect(made.sealed == hex(
            "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d63dbea45e8ca9671282fafb69da92728b"
            + "1a71de0a9e060b2905d6a5b67ecd3b3692ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
            + "3ff4def08e4b7a9de576d26586cec64b6116"))
        #expect(made.tag == hex("1ae10b594f09e26a7e902ecbd0600691"))
        #expect(cipher.open(key: key, nonce: nonce, aad: aad, sealed: made.sealed, tag: made.tag) == plain)
    }

    /// RFC 5869's first case, worked with SHA-512, and the keys PROTOCOL.md
    /// makes from the stand-ins' `k`.
    @Test(arguments: both) func makesKeysAsTheStandardSays(cipher: LinkCipher) {
        #expect(cipher.derive(key: [UInt8](repeating: 0x0b, count: 22), salt: hex("000102030405060708090a0b0c"),
                              info: hex("f0f1f2f3f4f5f6f7f8f9"), count: 42)
            == hex("832390086cda71fb47625bb5ceb168e4c8e26a1a16ed34d9fc7fe92c1481579338da362cb8d9f925d7cb"))
        let k = Array(Core.standInKey.utf8), salt = Array("onlooker 2".utf8)
        #expect(cipher.derive(key: k, salt: salt, info: Array("control headset".utf8), count: 32)
            == hex("1faf1e6c7370be9160fb15e2b72cf106a6ffd60691e46c9d0630b5264904b8ae"))
        #expect(cipher.derive(key: k, salt: salt, info: Array("control phone".utf8), count: 32)
            == hex("dfd98e90fd144d05122cac8753a183e4ec8ebceb99c50edf2f0e8a9d5b409900"))
        #expect(cipher.derive(key: k, salt: salt, info: Array("video".utf8) + (0..<16).map { UInt8($0) }, count: 32)
            == hex("68652cfc7b5acfe5317f048dd9b8ad939db03456b122deb10a0ad0c7582b6ad8"))
    }

    /// Sizes the link uses, from nothing to the largest video packet.
    @Test func eachOpensWhatTheOtherSealed() throws {
        for size in [0, 1, 63, 64, 65, 300, 1200, 50_000, 1_048_600] {
            let key = random(32), nonce = random(12), aad = random(4), plain = random(size)
            let system = try #require(LinkCipher.system.seal(key: key, nonce: nonce, aad: aad, plain: plain))
            let builtin = try #require(LinkCipher.builtin.seal(key: key, nonce: nonce, aad: aad, plain: plain))
            #expect(system.sealed == builtin.sealed && system.tag == builtin.tag, "size \(size)")
            #expect(LinkCipher.builtin.open(key: key, nonce: nonce, aad: aad, sealed: system.sealed, tag: system.tag) == plain)
            #expect(LinkCipher.system.open(key: key, nonce: nonce, aad: aad, sealed: builtin.sealed, tag: builtin.tag) == plain)
        }
    }

    @Test(arguments: both) func refusesWhatWasChanged(cipher: LinkCipher) throws {
        let key = random(32), nonce = random(12), aad = random(4), plain = random(200)
        let made = try #require(cipher.seal(key: key, nonce: nonce, aad: aad, plain: plain))
        var sealed = made.sealed, tag = made.tag, otherKey = key, otherAad = aad, otherNonce = nonce
        sealed[7] ^= 1; tag[0] ^= 1; otherKey[31] ^= 1; otherAad[0] ^= 1; otherNonce[11] ^= 1
        #expect(cipher.open(key: key, nonce: nonce, aad: aad, sealed: sealed, tag: made.tag) == nil)
        #expect(cipher.open(key: key, nonce: nonce, aad: aad, sealed: made.sealed, tag: tag) == nil)
        #expect(cipher.open(key: otherKey, nonce: nonce, aad: aad, sealed: made.sealed, tag: made.tag) == nil)
        #expect(cipher.open(key: key, nonce: nonce, aad: otherAad, sealed: made.sealed, tag: made.tag) == nil)
        #expect(cipher.open(key: key, nonce: otherNonce, aad: aad, sealed: made.sealed, tag: made.tag) == nil)
    }

    /// The same buffer in and out, as the core seals a datagram.
    @Test(arguments: both) func sealsInPlace(cipher: LinkCipher) throws {
        let key = random(32), nonce = random(12), aad = random(4), plain = random(500)
        let wanted = try #require(cipher.seal(key: key, nonce: nonce, aad: aad, plain: plain))
        var buffer = plain, tag = [UInt8](repeating: 0, count: 16)
        let functions = cipher.functions()
        let status = buffer.withUnsafeMutableBufferPointer { b in
            functions.seal(functions.context, key, nonce, aad, aad.count, b.baseAddress, b.count, b.baseAddress, &tag)
        }
        #expect(status == 0 && buffer == wanted.sealed && tag == wanted.tag)
    }

    /// The core hands in no null pointer. Apple's cipher refuses one: it
    /// would stop the app.
    @Test func theSystemsRefusesANullPointer() {
        let key = random(32), nonce = random(12), plain = random(8)
        var sealed = [UInt8](repeating: 0, count: 8), tag = [UInt8](repeating: 0, count: 16)
        let functions = LinkCipher.system.functions()
        #expect(functions.seal(nil, key, nonce, nil, 0, plain, plain.count, &sealed, &tag) != 0)
        #expect(functions.open(nil, key, nonce, nil, 0, sealed, sealed.count, tag, &sealed) != 0)
        #expect(functions.derive(nil, key, key.count, nil, 0, nil, 0, &sealed, sealed.count) != 0)
    }
}
