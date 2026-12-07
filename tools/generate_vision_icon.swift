// SPDX-License-Identifier: GPL-3.0-or-later
// The Vision Pro app's layered icon (0.22.x): the same olive enamel and cream "42" as
// tools/generate_app_icon.swift, split into a back layer and a floating front layer.
// visionOS masks the icon to a circle and adds the depth, shadow and parallax itself.
// Build with: swift tools/generate_vision_icon.swift <folder>  (writes Back.png and Front.png, 1024 px)
import CoreGraphics
import Foundation
import ImageIO
import UniformTypeIdentifiers

let rgb = CGColorSpace(name: CGColorSpace.sRGB)!

func color(_ hex: UInt32, _ alpha: CGFloat = 1) -> CGColor {
    let channels = [16, 8, 0].map { CGFloat((hex >> $0) & 255) / 255 }
    return CGColor(colorSpace: rgb, components: channels + [alpha])!
}

func outline(_ points: [(Int, Int)], into path: CGMutablePath) {
    for (index, p) in points.enumerated() {
        let point = CGPoint(x: p.0, y: p.1)
        if index == 0 { path.move(to: point) } else { path.addLine(to: point) }
    }
    path.closeSubpath()
}

func canvas(opaque: Bool) -> CGContext {
    let ctx = CGContext(data: nil, width: 1024, height: 1024, bitsPerComponent: 8, bytesPerRow: 1024 * 4, space: rgb,
                        bitmapInfo: (opaque ? CGImageAlphaInfo.noneSkipLast : CGImageAlphaInfo.premultipliedLast).rawValue)!
    ctx.translateBy(x: 0, y: 1024)
    ctx.scaleBy(x: 1, y: -1) // y down, as the drawing below was written
    return ctx
}

func gradient(_ ctx: CGContext, _ path: CGPath, _ colors: [CGColor], _ start: CGPoint, _ end: CGPoint) {
    ctx.saveGState()
    ctx.addPath(path)
    ctx.clip(using: .evenOdd)
    let gradient = CGGradient(colorsSpace: rgb, colors: colors as CFArray, locations: nil)!
    ctx.drawLinearGradient(gradient, start: start, end: end, options: [.drawsBeforeStartLocation, .drawsAfterEndLocation])
    ctx.restoreGState()
}

func ring(_ ctx: CGContext, radius: CGFloat, width: CGFloat, _ ink: CGColor) {
    ctx.addEllipse(in: CGRect(x: 512 - radius, y: 512 - radius, width: 2 * radius, height: 2 * radius))
    ctx.setLineWidth(width)
    ctx.setStrokeColor(ink)
    ctx.strokePath()
}

// The enamel, full bleed (the system cuts the circle), with the plate's bevels as rings.
func back() -> CGImage {
    let ctx = canvas(opaque: true)
    gradient(ctx, CGPath(rect: CGRect(x: 0, y: 0, width: 1024, height: 1024), transform: nil),
             [color(0x63704b), color(0x505e40), color(0x3f4c35)], CGPoint(x: 120, y: 60), CGPoint(x: 700, y: 1000))
    ring(ctx, radius: 452, width: 5, color(0x748060))
    ring(ctx, radius: 430, width: 4, color(0x384831))
    ring(ctx, radius: 426, width: 2, color(0x93a276, 0.28))
    return ctx.makeImage()!
}

// The cream digits alone; the system draws their shadow on the enamel.
func front() -> CGImage {
    let ctx = canvas(opaque: false)
    let digits = CGMutablePath()
    outline([(352,311),(451,311),(451,544),(491,544),(491,617),(451,617),(451,707),
             (371,707),(371,617),(178,617),(178,551)], into: digits)
    outline([(371,416),(276,544),(371,544)], into: digits)
    outline([(525,374),(589,311),(765,311),(830,375),(830,484),(617,630),(835,630),(835,707),
             (521,707),(521,604),(744,452),(744,405),(728,389),(626,389),(607,408),(607,443),(525,443)], into: digits)
    ctx.translateBy(x: 6, y: 3) // the digits' box is centred on the icon
    gradient(ctx, digits, [color(0xf3eed6), color(0xded7b8)], CGPoint(x: 0, y: 311), CGPoint(x: 0, y: 707))
    return ctx.makeImage()!
}

func write(_ image: CGImage, to url: URL) throws {
    guard let writer = CGImageDestinationCreateWithURL(url as CFURL, UTType.png.identifier as CFString, 1, nil)
    else { throw CocoaError(.fileWriteUnknown) }
    CGImageDestinationAddImage(writer, image, nil)
    guard CGImageDestinationFinalize(writer) else { throw CocoaError(.fileWriteUnknown) }
}

guard CommandLine.arguments.count == 2 else {
    FileHandle.standardError.write(Data("Usage: swift tools/generate_vision_icon.swift <folder>\n".utf8))
    exit(2)
}
let folder = URL(fileURLWithPath: CommandLine.arguments[1], isDirectory: true)
try FileManager.default.createDirectory(at: folder, withIntermediateDirectories: true)
try write(back(), to: folder.appendingPathComponent("Back.png"))
try write(front(), to: folder.appendingPathComponent("Front.png"))
