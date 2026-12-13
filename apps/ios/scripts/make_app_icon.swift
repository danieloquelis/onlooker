// Draws the app icon: the brand tile's gradient and the headset glyph, from
// the mockups (mockups/gen/v3.py, lineicon.py). iOS cuts the icon's shape.
//
//     swift apps/ios/scripts/make_app_icon.swift
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

let size = 1024.0
let here = URL(fileURLWithPath: #filePath).deletingLastPathComponent()
let folder = here.appending(path: "../App/Resources/Assets.xcassets/AppIcon.appiconset").standardized

let space = CGColorSpace(name: CGColorSpace.sRGB)!
// No alpha: iOS refuses icons with it.
let context = CGContext(data: nil, width: Int(size), height: Int(size), bitsPerComponent: 8, bytesPerRow: 0,
                        space: space, bitmapInfo: CGImageAlphaInfo.noneSkipLast.rawValue)!
func colour(_ hex: UInt32, _ alpha: Double = 1) -> CGColor {
    CGColor(colorSpace: space, components: [Double(hex >> 16 & 255) / 255, Double(hex >> 8 & 255) / 255,
                                            Double(hex & 255) / 255, alpha])!
}

// Brand tone: 155 degrees, #B4A9FF, #7E6BFF at 48 %, #4F3BD6. Core Graphics
// has y up: top left is (0, size).
let gradient = CGGradient(colorsSpace: space, colors: [colour(0xB4A9FF), colour(0x7E6BFF), colour(0x4F3BD6)] as CFArray,
                          locations: [0, 0.48, 1])!
context.drawLinearGradient(gradient, start: CGPoint(x: size * 0.25, y: size), end: CGPoint(x: size * 0.75, y: 0),
                           options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
// The top highlight.
let highlight = CGGradient(colorsSpace: space, colors: [colour(0xFFFFFF, 0.26), colour(0xFFFFFF, 0)] as CFArray,
                           locations: [0, 1])!
context.drawLinearGradient(highlight, start: CGPoint(x: 0, y: size), end: CGPoint(x: 0, y: size / 2), options: [])

// The headset glyph on its 24-unit grid, scaled to half the icon and centred.
let path = CGMutablePath()
let scale = size * 0.56 / 24, offset = (size - 24 * scale) / 2
func p(_ x: Double, _ y: Double) -> CGPoint { CGPoint(x: offset + x * scale, y: size - (offset + y * scale)) }
path.move(to: p(6, 7.5)); path.addLine(to: p(18, 7.5))
path.addCurve(to: p(22, 11.8), control1: p(20.6, 7.5), control2: p(22, 9.2))
path.addLine(to: p(22, 12.8))
path.addCurve(to: p(17.7, 17.5), control1: p(22, 15.8), control2: p(20.3, 17.5))
path.addLine(to: p(15.8, 17.5))
path.addCurve(to: p(12, 15.4), control1: p(14.5, 17.5), control2: p(13.8, 15.4))
path.addCurve(to: p(8.2, 17.5), control1: p(10.2, 15.4), control2: p(9.5, 17.5))
path.addLine(to: p(6.3, 17.5))
path.addCurve(to: p(2, 12.8), control1: p(3.7, 17.5), control2: p(2, 15.8))
path.addLine(to: p(2, 11.8))
path.addCurve(to: p(6, 7.5), control1: p(2, 9.2), control2: p(3.4, 7.5))
path.closeSubpath()
context.setShadow(offset: CGSize(width: 0, height: -10), blur: 18, color: colour(0x000000, 0.35))
context.setStrokeColor(colour(0xFFFFFF))
context.setLineWidth(2 * scale)
context.setLineCap(.round)
context.setLineJoin(.round)
context.addPath(path)
context.strokePath()

try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
let file = CGImageDestinationCreateWithURL(folder.appending(path: "AppIcon.png") as CFURL, UTType.png.identifier as CFString, 1, nil)!
CGImageDestinationAddImage(file, context.makeImage()!, nil)
guard CGImageDestinationFinalize(file) else { fatalError("could not write the icon") }
try """
{
  "images" : [ { "filename" : "AppIcon.png", "idiom" : "universal", "platform" : "ios", "size" : "1024x1024" } ],
  "info" : { "author" : "xcode", "version" : 1 }
}
""".write(to: folder.appending(path: "Contents.json"), atomically: true, encoding: .utf8)
print("wrote", folder.path)
