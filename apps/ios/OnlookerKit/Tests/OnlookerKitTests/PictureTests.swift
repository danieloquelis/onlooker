import AVFoundation
import CoreImage
import CoreVideo
import OnlookerCore
import simd
import Testing
@testable import OnlookerKit

/// A decoded frame as the decoder gives it: 4:2:0 video range, colour (top)
/// above alpha (bottom). Here: white content, solid on the left half of the
/// picture and absent on the right; or, with `topHalf`, solid on the top
/// half and absent below.
///
/// `distances` puts the depth experiment's levels (docs/DESIGN.md, "Depth")
/// in the blue colour difference of the alpha half: the first on the left
/// half of the picture, the second on the right.
///
/// `paddedRows`: each row takes more bytes than its pixels, as the iPhone's
/// decoder makes them (1472 for 1440) and the Mac's does not.
private func decodedFrame(width: Int, height: Int, topHalf: Bool = false, solidEverywhere: Bool = false,
                          distances: (left: UInt8, right: UInt8)? = nil, paddedRows: Bool = false) throws -> CVPixelBuffer {
    var made: CVPixelBuffer?
    var wanted: [CFString: Any] = [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary]
    if paddedRows { wanted[kCVPixelBufferBytesPerRowAlignmentKey] = 2 * width }
    let attributes = wanted as CFDictionary
    CVPixelBufferCreate(nil, width, 2 * height, kCVPixelFormatType_420YpCbCr8BiPlanarVideoRange, attributes, &made)
    let buffer = try #require(made)
    CVPixelBufferLockBaseAddress(buffer, [])
    defer { CVPixelBufferUnlockBaseAddress(buffer, []) }
    let luma = CVPixelBufferGetBaseAddressOfPlane(buffer, 0)!.assumingMemoryBound(to: UInt8.self)
    let lumaStride = CVPixelBufferGetBytesPerRowOfPlane(buffer, 0)
    for y in 0..<(2 * height) {
        for x in 0..<width {
            // Colour: premultiplied, so black where alpha is 0. Alpha: 235 is 1, 16 is 0.
            let solid = solidEverywhere || (topHalf ? y % height < height / 2 : x < width / 2)
            luma[y * lumaStride + x] = solid ? 235 : 16
        }
    }
    let chroma = CVPixelBufferGetBaseAddressOfPlane(buffer, 1)!.assumingMemoryBound(to: UInt8.self)
    let chromaStride = CVPixelBufferGetBytesPerRowOfPlane(buffer, 1)
    for y in 0..<height { for x in 0..<width { chroma[y * chromaStride + x] = 128 } }
    if let distances {
        // The alpha half's rows are the lower half of this plane; blue is the first of each pair.
        for y in (height / 2)..<height {
            for x in stride(from: 0, to: width, by: 2) {
                chroma[y * chromaStride + x] = x < width / 2 ? distances.left : distances.right
            }
        }
    }
    return buffer
}

/// The colour at a point of a BGRA buffer.
private func pixel(_ buffer: CVPixelBuffer, x: Int, y: Int) -> (r: UInt8, g: UInt8, b: UInt8, a: UInt8) {
    CVPixelBufferLockBaseAddress(buffer, .readOnly)
    defer { CVPixelBufferUnlockBaseAddress(buffer, .readOnly) }
    let base = CVPixelBufferGetBaseAddress(buffer)!.assumingMemoryBound(to: UInt8.self)
    let p = base + y * CVPixelBufferGetBytesPerRow(buffer) + x * 4
    return (p[2], p[1], p[0], p[3])
}

@Suite struct CompositorTests {
    @Test func contentOverCamera() throws {
        let video = try decodedFrame(width: 64, height: 48)
        // The camera image at twice the picture's size: the content is scaled to it.
        let camera = CIImage(color: CIColor(red: 1, green: 0, blue: 0)).cropped(to: CGRect(x: 0, y: 0, width: 128, height: 96))
        let renderer = PictureRenderer()
        let out = try #require(renderer.render(Compositor.compose(video: video, over: camera)))
        #expect(CVPixelBufferGetWidth(out) == 128 && CVPixelBufferGetHeight(out) == 96)
        let left = pixel(out, x: 20, y: 48), right = pixel(out, x: 108, y: 48)
        // Solid white content hides the camera; where there is none, the camera shows.
        #expect(left.r > 250 && left.g > 250 && left.b > 250)
        #expect(right.r > 250 && right.g < 5 && right.b < 5)
        // Alpha one everywhere: adding images must not leave it at two.
        #expect(left.a == 255 && right.a == 255)
    }

    /// Distances in the alpha half's colour difference leave the picture as
    /// it was: alpha is its brightness alone. Read as a colour, a far
    /// distance there is a strong blue, which would take the blue out of
    /// the camera image wherever there is no content.
    @Test func distancesDoNotTintThePicture() throws {
        let video = try decodedFrame(width: 64, height: 48, distances: (left: 40, right: 240))
        let camera = CIImage(color: CIColor(red: 1, green: 1, blue: 1)).cropped(to: CGRect(x: 0, y: 0, width: 128, height: 96))
        let out = try #require(PictureRenderer().render(Compositor.compose(video: video, over: camera)))
        let left = pixel(out, x: 20, y: 48), right = pixel(out, x: 108, y: 48)
        #expect(left.r > 250 && left.g > 250 && left.b > 250)
        #expect(right.r > 250 && right.g > 250 && right.b > 250)
    }

    /// Depth decides (the user's two rules, 2026-12-14): a person in front
    /// of content covers it, a person behind it is covered, and a drawn
    /// hand on the real one it follows stays. Solid white content at 1 m
    /// on the left half of the picture, content with no distance on the
    /// right; a red camera image; a person everywhere, at `near` in the
    /// top half of the image and `far` below.
    private func byDepth(near: Float, far: Float, person: UInt8 = 255, rule: DepthRule = .core,
                         paddedRows: Bool = false) throws -> CVPixelBuffer {
        let (video, mask, depth) = try depthScene(near: near, far: far, person: person, paddedRows: paddedRows)
        let camera = CIImage(color: CIColor(red: 1, green: 0, blue: 0)).cropped(to: CGRect(x: 0, y: 0, width: 128, height: 96))
        return try #require(PictureRenderer().render(
            Compositor.compose(video: video, over: camera, people: mask, depth: depth, rule: rule)))
    }

    private func depthScene(near: Float, far: Float, person: UInt8 = 255, paddedRows: Bool = false) throws
        -> (video: CVPixelBuffer, mask: CVPixelBuffer, depth: CVPixelBuffer) {
        let video = try decodedFrame(width: 64, height: 48, solidEverywhere: true,
                                     distances: (left: UInt8(DepthRule.level(metres: 1).rounded()),
                                                 right: UInt8(DepthRule.core.farLevel)), paddedRows: paddedRows)
        let attributes = [kCVPixelBufferIOSurfacePropertiesKey: [:]] as CFDictionary
        var made: CVPixelBuffer?
        CVPixelBufferCreate(nil, 32, 24, kCVPixelFormatType_OneComponent8, attributes, &made)
        let mask = try #require(made)
        CVPixelBufferCreate(nil, 32, 24, kCVPixelFormatType_DepthFloat32, attributes, &made)
        let depth = try #require(made)
        CVPixelBufferLockBaseAddress(mask, [])
        CVPixelBufferLockBaseAddress(depth, [])
        let m = CVPixelBufferGetBaseAddress(mask)!.assumingMemoryBound(to: UInt8.self)
        let mStride = CVPixelBufferGetBytesPerRow(mask), dStride = CVPixelBufferGetBytesPerRow(depth)
        for y in 0..<24 {
            let row = (CVPixelBufferGetBaseAddress(depth)! + y * dStride).assumingMemoryBound(to: Float32.self)
            for x in 0..<32 {
                m[y * mStride + x] = person
                row[x] = y < 12 ? near : far
            }
        }
        CVPixelBufferUnlockBaseAddress(depth, [])
        CVPixelBufferUnlockBaseAddress(mask, [])
        return (video, mask, depth)
    }

    /// A take may try another margin: a hand 5 cm in front of content is
    /// hidden by the core's 10 cm and shows with 2 cm.
    @Test func aTakeMayTryAnotherMargin() throws {
        var out = try byDepth(near: 0.95, far: 0.95)
        var left = pixel(out, x: 16, y: 24)
        #expect(left.g > 240 && left.b > 240)   // the white content
        let tried = DepthRule.core.with(margin: 0.02)
        #expect(tried.margin == 0.02 && tried.ramp == 0.02)
        out = try byDepth(near: 0.95, far: 0.95, rule: tried)
        left = pixel(out, x: 16, y: 24)
        #expect(left.r > 240 && left.g < 16 && left.b < 16)   // the red camera image
    }

    /// The take log's measurement: where the mask says person and the
    /// content has a distance, how much farther the content is.
    @Test func whatTheRuleHadToWorkWith() throws {
        let scene = try depthScene(near: 0.5, far: 1.5)
        let a = try #require(DepthAgreement.measure(video: scene.video, people: scene.mask, depth: scene.depth))
        // 32 by 24 places, a person on all, depth on all; content with a distance on the left half.
        #expect(a.people == 768 && a.measured == 768 && a.withContent == 384)
        #expect(abs(a.content - 1) < 0.02)
        // Top half: the person 0.5 m in front. Bottom half: 0.5 m behind.
        #expect(abs(a.behind[0] + 0.5) < 0.02 && abs(a.behind[4] - 0.5) < 0.02)
        let none = try depthScene(near: 0.5, far: 0.5, person: 0)
        let b = try #require(DepthAgreement.measure(video: none.video, people: none.mask, depth: none.depth))
        #expect(b.people == 0 && b.behind.isEmpty)
    }

    /// The iPhone's decoder pads each row of a frame. With rows like that
    /// the distances were handed to Core Image 32 bytes short, it made an
    /// image of nothing without a word, and content stayed in front in
    /// four takes (2026-12-14; docs/DESIGN.md, "Depth").
    @Test func paddedRowsKeepTheirDistances() throws {
        let scene = try depthScene(near: 0.5, far: 1.5, paddedRows: true)
        #expect(CVPixelBufferGetBytesPerRowOfPlane(scene.video, 1) > CVPixelBufferGetWidth(scene.video))
        let context = PictureRenderer().context
        let a = try #require(DepthAgreement.measure(video: scene.video, people: scene.mask, depth: scene.depth))
        let seen = try Compositor.seen(video: scene.video, people: scene.mask, depth: scene.depth,
                                       in: CGRect(x: 0, y: 0, width: 128, height: 96), context: context)
        #expect(a.front == 192 && abs(seen.shown - a.front) <= 16)
        #expect(abs(seen.level - a.meanLevel) < 2)
        // An arm at 0.5 m covers the cube at 1 m: the red camera image, top left.
        let out = try byDepth(near: 0.5, far: 1.5, paddedRows: true)
        let top = pixel(out, x: 20, y: 20)
        #expect(top.r > 240 && top.g < 16 && top.b < 16)
    }

    /// What Core Image made of the rule is what the processor counts: the
    /// take log carries both, because on the iPhone they once differed
    /// while every test here passed.
    @Test func coreImageSeesWhatTheProcessorCounts() throws {
        let scene = try depthScene(near: 0.5, far: 1.5)
        let context = PictureRenderer().context
        let a = try #require(DepthAgreement.measure(video: scene.video, people: scene.mask, depth: scene.depth))
        let seen = try Compositor.seen(video: scene.video, people: scene.mask, depth: scene.depth,
                                       in: CGRect(x: 0, y: 0, width: 128, height: 96), context: context)
        // The person is in front of content in the top left quarter: 16 by 12 places.
        #expect(a.front == 192 && seen.places == 768)
        #expect(abs(seen.shown - a.front) <= 16)   // an edge's worth, from the stretching
        #expect(a.frontAnywhere == 192 && abs(seen.shownAnywhere - 192) <= 16)
        #expect(abs(a.meanReal - 1) < 0.001 && abs(seen.real - a.meanReal) < 0.02)
        #expect(abs(seen.level - a.meanLevel) < 2)
    }

    @Test func depthDecidesWhatIsInFront() throws {
        let rule = DepthRule.core
        let level = DepthRule.level(metres: 1)
        // An arm at 0.5 m covers the cube at 1 m; one at 1.5 m is covered by it.
        #expect(DepthRule.realInFront(real: 0.5, level: level) == 1 && DepthRule.realInFront(real: 1.5, level: level) == 0)
        var out = try byDepth(near: 0.5, far: 1.5)
        var top = pixel(out, x: 20, y: 20), bottom = pixel(out, x: 20, y: 76)
        #expect(top.r > 250 && top.g < 5 && top.b < 5)
        #expect(bottom.r > 250 && bottom.g > 250 && bottom.b > 250)
        // Content with no distance stays in front of anything.
        let noDistance = pixel(out, x: 108, y: 20)
        #expect(noDistance.g > 250 && noDistance.b > 250)

        // The drawn hand on the real one, 3 cm off either way: the drawn one stays.
        out = try byDepth(near: 0.97, far: 1.03)
        top = pixel(out, x: 20, y: 20); bottom = pixel(out, x: 20, y: 76)
        #expect(top.g > 250 && bottom.g > 250)

        // At the margin the content still covers; past the margin and the
        // ramp the person does; halfway up the ramp it is a mix, as the core says.
        out = try byDepth(near: 1 - rule.margin - rule.ramp - 0.01, far: 1 - rule.margin + 0.01)
        top = pixel(out, x: 20, y: 20); bottom = pixel(out, x: 20, y: 76)
        #expect(top.g < 5 && bottom.g > 250)
        let halfway = 1 - rule.margin - rule.ramp / 2
        #expect(abs(DepthRule.realInFront(real: halfway, level: level) - 0.5) < 0.2)
        out = try byDepth(near: halfway, far: halfway)
        top = pixel(out, x: 20, y: 20)
        #expect(top.g > 40 && top.g < 245)

        // No person there: the content stays, whatever the depth.
        out = try byDepth(near: 0.5, far: 0.5, person: 0)
        top = pixel(out, x: 20, y: 20)
        #expect(top.g > 250 && top.b > 250)
        // No depth there (the sensor says 0): the content stays.
        out = try byDepth(near: 0, far: 0)
        top = pixel(out, x: 20, y: 20)
        #expect(top.g > 250 && top.b > 250)
    }

    /// With the person mask, the camera shows where it says person, content
    /// or not; elsewhere the picture is as without it. The mask is coarser
    /// than the image, as the camera's is.
    @Test func peopleInFrontOfTheContent() throws {
        let video = try decodedFrame(width: 64, height: 48)   // solid white content on the left half
        let camera = CIImage(color: CIColor(red: 1, green: 0, blue: 0)).cropped(to: CGRect(x: 0, y: 0, width: 128, height: 96))
        // A person in the top half of the image, in a mask a quarter its size.
        var made: CVPixelBuffer?
        CVPixelBufferCreate(nil, 32, 24, kCVPixelFormatType_OneComponent8,
                            [kCVPixelBufferIOSurfacePropertiesKey: [:] as CFDictionary] as CFDictionary, &made)
        let mask = try #require(made)
        CVPixelBufferLockBaseAddress(mask, [])
        let base = CVPixelBufferGetBaseAddress(mask)!.assumingMemoryBound(to: UInt8.self)
        let stride = CVPixelBufferGetBytesPerRow(mask)
        for y in 0..<24 { for x in 0..<32 { base[y * stride + x] = y < 12 ? 255 : 0 } }
        CVPixelBufferUnlockBaseAddress(mask, [])

        let renderer = PictureRenderer()
        // The copy the session keeps is the mask, byte for byte.
        let kept = try #require(renderer.copy(mask: mask))
        let out = try #require(renderer.render(Compositor.compose(video: video, over: camera, people: kept)))
        // Rows count from the top. Over the content: the person above, the content below.
        let person = pixel(out, x: 20, y: 24), content = pixel(out, x: 20, y: 72)
        #expect(person.r > 250 && person.g < 5 && person.b < 5 && person.a == 255)
        #expect(content.r > 250 && content.g > 250 && content.b > 250 && content.a == 255)
        // Where there is no content the camera shows either way.
        let beside = pixel(out, x: 108, y: 24), below = pixel(out, x: 108, y: 72)
        #expect(beside.r > 250 && beside.g < 5 && below.r > 250 && below.g < 5)
        // The edge is where the mask has it, softened over a few pixels at most.
        #expect(pixel(out, x: 20, y: 40).g < 5 && pixel(out, x: 20, y: 56).g > 250)
    }

    /// A correction that moves the picture 8 of its pixels to the right
    /// moves the content's edge with it, and leaves the camera where the
    /// moved picture no longer covers the image.
    @Test func correctionMovesTheContentSideways() throws {
        let video = try decodedFrame(width: 64, height: 48)
        let camera = CIImage(color: CIColor(red: 1, green: 0, blue: 0)).cropped(to: CGRect(x: 0, y: 0, width: 128, height: 96))
        let right = simd_float3x3(rows: [SIMD3(1, 0, 8), SIMD3(0, 1, 0), SIMD3(0, 0, 1)])
        let out = try #require(PictureRenderer().render(Compositor.compose(video: video, over: camera, correction: right)))
        // The edge was at 32 of the picture's pixels, 64 of the camera's; now at 40 and 80.
        let before = pixel(out, x: 72, y: 48), after = pixel(out, x: 88, y: 48)
        #expect(before.r > 250 && before.g > 250 && before.b > 250)
        #expect(after.r > 250 && after.g < 5 && after.b < 5)
        // The strip the picture moved away from has no content: the camera.
        let uncovered = pixel(out, x: 6, y: 48)
        #expect(uncovered.r > 250 && uncovered.g < 5 && uncovered.b < 5 && uncovered.a == 255)
    }

    /// Down in the picture (v counts from the top) is down on the screen.
    @Test func correctionMovesTheContentDown() throws {
        let video = try decodedFrame(width: 64, height: 48, topHalf: true)
        let camera = CIImage(color: CIColor(red: 1, green: 0, blue: 0)).cropped(to: CGRect(x: 0, y: 0, width: 128, height: 96))
        let renderer = PictureRenderer()
        let plain = try #require(renderer.render(Compositor.compose(video: video, over: camera)))
        // Rows of the buffer count from the top: content above row 48, camera below.
        #expect(pixel(plain, x: 64, y: 40).g > 250 && pixel(plain, x: 64, y: 56).g < 5)
        let down = simd_float3x3(rows: [SIMD3(1, 0, 0), SIMD3(0, 1, 6), SIMD3(0, 0, 1)])
        let out = try #require(renderer.render(Compositor.compose(video: video, over: camera, correction: down)))
        // 6 of the picture's pixels down is 12 of the camera's: the edge is at row 60.
        #expect(pixel(out, x: 64, y: 56).g > 250 && pixel(out, x: 64, y: 64).g < 5)
    }

    /// The matrix from the core, for a phone that turned to its left: far
    /// content belongs further right in the image.
    @Test func correctionFromTwoRotations() throws {
        let lens = Lens(focalLength: [1500, 1500], principalPoint: [960, 720], imageSize: [1920, 1440])
        let left = simd_quatf(angle: 0.01, axis: [0, 1, 0])   // 0.57 degrees
        let matrix = try #require(PictureCorrection.matrix(lens: lens, scale: 0.75, drawn: simd_quatf(angle: 0, axis: [0, 1, 0]),
                                                           image: left))
        let centre = matrix * SIMD3<Float>(720, 540, 1)
        // 1500 * 0.75 pixels of focal length, times tan(0.01).
        #expect(abs(centre.x / centre.z - (720 + 1125 * tan(0.01))) < 0.05)
        #expect(abs(centre.y / centre.z - 540) < 0.05)
    }

    @Test func uprightTurnsAQuarter() {
        let landscape = CIImage(color: .black).cropped(to: CGRect(x: 0, y: 0, width: 1440, height: 1080))
        let upright = Compositor.upright(landscape)
        #expect(upright.extent == CGRect(x: 0, y: 0, width: 1080, height: 1440))
    }
}

@Suite struct RecordingTests {
    /// One second of pictures makes a file that opens and lasts a second.
    @Test func recordingPlays() async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        let library = try MediaLibrary(folder: folder)
        defer { try? FileManager.default.removeItem(at: folder) }
        let renderer = PictureRenderer()
        let recorder = TakeRecorder(url: library.newVideoURL())
        for i in 0..<30 {
            let image = CIImage(color: CIColor(red: Double(i) / 30, green: 0.5, blue: 0))
                .cropped(to: CGRect(x: 0, y: 0, width: 540, height: 720))
            let buffer = try #require(renderer.render(image))
            try recorder.append(buffer, at: 100 + Double(i) / 30)
            try await Task.sleep(for: .milliseconds(5))
        }
        let url = try #require(try await recorder.finish())
        #expect(recorder.appended == 30)

        let asset = AVURLAsset(url: url)
        let duration = try await asset.load(.duration).seconds
        let tracks = try await asset.loadTracks(withMediaType: .video)
        #expect(tracks.count == 1)
        #expect(abs(duration - 1.0) < 0.1)
        #expect(library.items().map(\.kind) == [.video])
    }

    /// Two seconds of pictures with the headset's sound: a beep at each half
    /// second of the phone's clock, in packets as the Quest 3 sends them.
    /// The file has a sound track, and the beeps are where their times say.
    @Test func recordingHasTheSoundWhereItsTimesSay() async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        let library = try MediaLibrary(folder: folder)
        defer { try? FileManager.default.removeItem(at: folder) }
        let renderer = PictureRenderer()
        let format = SoundFormat(rate: 24000, channels: 2)
        let recorder = TakeRecorder(url: library.newVideoURL(), sound: format)

        // The first picture is at 100.2 s; sound starts before it, at 100.
        let zero = 100.2, block = 512
        func packet(_ index: Int) -> (Data, Double) {
            var data = Data(capacity: block * 4)
            for i in 0..<block {
                let t = 100 + Double(index * block + i) / 24000
                let into = t - (t * 2).rounded(.down) / 2   // since the last half second
                let v = into < 0.05 ? Int16(8000 * sin(2 * Double.pi * 1000 * into)) : 0
                for _ in 0..<2 { withUnsafeBytes(of: v.littleEndian) { data.append(contentsOf: $0) } }
            }
            return (data, 100 + Double(index * block) / 24000)
        }
        var sent = 0
        func sound(until time: Double, losing lost: Int? = nil) {
            while 100 + Double(sent * block) / 24000 < time {
                let (data, at) = packet(sent)
                if sent != lost { recorder.appendSound(data, format: format, at: at) }
                sent += 1
            }
        }
        sound(until: zero + 0.02)   // before the first picture: kept, and cut at the file's zero
        for i in 0..<60 {
            let image = CIImage(color: CIColor(red: Double(i) / 60, green: 0.5, blue: 0))
                .cropped(to: CGRect(x: 0, y: 0, width: 540, height: 720))
            let buffer = try #require(renderer.render(image))
            let time = zero + Double(i) / 30
            try recorder.append(buffer, at: time)
            // The packet with the beep at 101.5 s in it never arrives.
            sound(until: time + 0.03, losing: Int((101.5 - 100) * 24000) / block)
            try await Task.sleep(for: .milliseconds(5))
        }
        let url = try #require(try await recorder.finish())
        #expect(recorder.appended == 60)
        #expect(recorder.soundDropped == 0)
        #expect(recorder.counts(from: .headset).breaks == 1)
        #expect(recorder.counts(from: .headset).silence == block)
        #expect(recorder.counts(from: .headset).late == 0)
        // What was sent after the zero, give or take the packet across it.
        #expect(abs(recorder.soundSamples - Int((2 - 1.0 / 30 + 0.03) * 24000)) <= 2 * block)

        let starts = try await soundStarts(in: url, rate: 24000, channels: 2)
        // Beeps at 100.5, 101.0 and 102.0 s. The packet in which the one
        // at 101.5 s began was lost: silence stands for it, and the rest of
        // that beep, from the next packet on, has not moved.
        let lost = Int((101.5 - 100) * 24000) / block
        let expected = [100.5 - zero, 101.0 - zero, 100 + Double((lost + 1) * block) / 24000 - zero, 102.0 - zero]
        #expect(starts.count == expected.count)
        for (start, wanted) in zip(starts, expected) {
            // AAC is not exact to the sample, and a beep takes a few samples to rise.
            #expect(abs(start - wanted) < 0.003)
        }
    }

    /// Sound from one source: `beep` seconds of a 1 kHz tone every `every`
    /// seconds of the phone's clock, the first `first` seconds after a whole
    /// one, in packets of `block` samples.
    private struct Beeper {
        let format: SoundFormat
        let block: Int
        let first: Double
        let every: Double
        var sent = 0

        mutating func packets(until time: Double) -> [(samples: Data, time: Double)] {
            var out: [(Data, Double)] = []
            let rate = Double(format.rate)
            while 100 + Double(sent * block) / rate < time {
                var data = Data(capacity: block * 2 * format.channels)
                for i in 0..<block {
                    let t = 100 + Double(sent * block + i) / rate - first
                    let into = t - (t / every).rounded(.down) * every
                    let v = into < 0.05 ? Int16(8000 * sin(2 * Double.pi * 1000 * into)) : 0
                    for _ in 0..<format.channels { withUnsafeBytes(of: v.littleEndian) { data.append(contentsOf: $0) } }
                }
                out.append((data, 100 + Double(sent * block) / rate))
                sent += 1
            }
            return out
        }
    }

    /// Where each sound starts after a tenth of a second of quiet, in
    /// seconds from the file's start; the file must have one sound track.
    private func soundStarts(in url: URL, rate: Int, channels: Int) async throws -> [Double] {
        let asset = AVURLAsset(url: url)
        let tracks = try await asset.loadTracks(withMediaType: .audio)
        #expect(tracks.count == 1)
        let track = try #require(tracks.first)
        let reader = try AVAssetReader(asset: asset)
        let output = AVAssetReaderTrackOutput(track: track, outputSettings: [
            AVFormatIDKey: kAudioFormatLinearPCM, AVLinearPCMBitDepthKey: 16, AVLinearPCMIsFloatKey: false,
            AVLinearPCMIsBigEndianKey: false, AVLinearPCMIsNonInterleaved: false,
            AVSampleRateKey: rate, AVNumberOfChannelsKey: channels,
        ])
        reader.add(output)
        #expect(reader.startReading())
        var starts: [Double] = []
        var quiet = 0
        while let buffer = output.copyNextSampleBuffer() {
            guard let block = CMSampleBufferGetDataBuffer(buffer) else { continue }
            let time = CMSampleBufferGetPresentationTimeStamp(buffer).seconds
            var data = Data(count: CMBlockBufferGetDataLength(block))
            let length = data.count
            data.withUnsafeMutableBytes { _ = CMBlockBufferCopyDataBytes(block, atOffset: 0, dataLength: length, destination: $0.baseAddress!) }
            data.withUnsafeBytes { bytes in
                let values = bytes.bindMemory(to: Int16.self)
                for i in 0..<(values.count / channels) {
                    if abs(Int(values[i * channels])) < 1500 { quiet += 1; continue }
                    if quiet >= rate / 10 { starts.append(time + Double(i) / Double(rate)) }
                    quiet = 0
                }
            }
        }
        #expect(reader.status == .completed)
        return starts
    }

    /// Two seconds of pictures with both sources: the headset's sound as the
    /// Quest 3 sends it, beeping on the whole seconds, and the phone's
    /// microphone at twice the rate with one channel, in blocks of a tenth
    /// of a second, beeping on the half seconds. One track has them all,
    /// each where its time says.
    @Test func recordingAddsThePhonesMicrophoneToTheHeadsetsSound() async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        let library = try MediaLibrary(folder: folder)
        defer { try? FileManager.default.removeItem(at: folder) }
        let renderer = PictureRenderer()
        var headset = Beeper(format: SoundFormat(rate: 24000, channels: 2), block: 512, first: 0, every: 1)
        var phone = Beeper(format: SoundFormat(rate: 48000, channels: 1), block: 4800, first: 0.5, every: 1)
        let recorder = TakeRecorder(url: library.newVideoURL(), sound: headset.format, origins: [.headset, .phone])

        let zero = 100.2
        func sound(until time: Double) {
            for p in headset.packets(until: time) { recorder.appendSound(p.samples, format: headset.format, at: p.time, from: .headset) }
            // A block from the microphone comes when its last sample has been heard.
            for p in phone.packets(until: time - 0.1) { recorder.appendSound(p.samples, format: phone.format, at: p.time, from: .phone) }
        }
        sound(until: zero + 0.02)
        for i in 0..<60 {
            let image = CIImage(color: CIColor(red: Double(i) / 60, green: 0.5, blue: 0))
                .cropped(to: CGRect(x: 0, y: 0, width: 540, height: 720))
            let buffer = try #require(renderer.render(image))
            let time = zero + Double(i) / 30
            try recorder.append(buffer, at: time)
            sound(until: time + 0.03)
            try await Task.sleep(for: .milliseconds(5))
        }
        let url = try #require(try await recorder.finish())
        #expect(recorder.sound == headset.format)
        #expect(recorder.soundDropped == 0)
        for origin in SoundOrigin.allCases {
            #expect(recorder.counts(from: origin).breaks == 0)
            #expect(recorder.counts(from: origin).late == 0)
        }
        // Everything the headset sent after the zero is in the file.
        #expect(abs(recorder.soundSamples - Int((2 - 1.0 / 30 + 0.03) * 24000)) <= 2 * 512)

        let starts = try await soundStarts(in: url, rate: 24000, channels: 2)
        let expected = [100.5, 101.0, 101.5, 102.0].map { $0 - zero }
        #expect(starts.count == expected.count)
        for (start, wanted) in zip(starts, expected) { #expect(abs(start - wanted) < 0.003) }
    }

    /// The phone's microphone alone: the file's sound is as the microphone gives it.
    @Test func recordingTakesThePhonesMicrophoneAlone() async throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        let library = try MediaLibrary(folder: folder)
        defer { try? FileManager.default.removeItem(at: folder) }
        let renderer = PictureRenderer()
        var headset = Beeper(format: SoundFormat(rate: 24000, channels: 2), block: 512, first: 0, every: 1)
        var phone = Beeper(format: SoundFormat(rate: 48000, channels: 1), block: 4800, first: 0.5, every: 1)
        // No format is known when the recording starts: the first packet's is taken.
        let recorder = TakeRecorder(url: library.newVideoURL(), origins: [.phone])

        let zero = 100.2
        func sound(until time: Double) {
            // The headset's is not asked for; what still comes is ignored.
            for p in headset.packets(until: time) { recorder.appendSound(p.samples, format: headset.format, at: p.time, from: .headset) }
            for p in phone.packets(until: time - 0.1) { recorder.appendSound(p.samples, format: phone.format, at: p.time, from: .phone) }
        }
        sound(until: zero + 0.02)
        for i in 0..<60 {
            let image = CIImage(color: CIColor(red: Double(i) / 60, green: 0.5, blue: 0))
                .cropped(to: CGRect(x: 0, y: 0, width: 540, height: 720))
            let buffer = try #require(renderer.render(image))
            let time = zero + Double(i) / 30
            try recorder.append(buffer, at: time)
            sound(until: time + 0.03)
            try await Task.sleep(for: .milliseconds(5))
        }
        let url = try #require(try await recorder.finish())
        #expect(recorder.sound == phone.format)
        #expect(recorder.soundDropped == 0 && recorder.counts(from: .phone).breaks == 0)
        let starts = try await soundStarts(in: url, rate: 48000, channels: 1)
        let expected = [100.5, 101.5].map { $0 - zero }
        #expect(starts.count == expected.count)
        for (start, wanted) in zip(starts, expected) { #expect(abs(start - wanted) < 0.003) }
    }

    @Test func photosSaveListAndDelete() throws {
        let folder = FileManager.default.temporaryDirectory.appending(path: UUID().uuidString)
        let library = try MediaLibrary(folder: folder)
        defer { try? FileManager.default.removeItem(at: folder) }
        let renderer = PictureRenderer()
        let buffer = try #require(renderer.render(CIImage(color: .green).cropped(to: CGRect(x: 0, y: 0, width: 64, height: 64))))
        let data = try #require(renderer.heif(of: buffer))
        let first = try library.savePhoto(data, at: Date(timeIntervalSince1970: 1000))
        let second = try library.savePhoto(data, at: Date(timeIntervalSince1970: 1000.5))
        #expect(first.url != second.url)
        #expect(library.items().count == 2)
        try library.delete(first)
        #expect(library.items().map(\.url) == [second.url])
    }
}
