// Draws the app icon at one size: swift tools/icon.swift <pixels> <out.png>
import AppKit

let size = CGFloat(Int(CommandLine.arguments[1])!)
let out = CommandLine.arguments[2]

let rep = NSBitmapImageRep(
    bitmapDataPlanes: nil, pixelsWide: Int(size), pixelsHigh: Int(size), bitsPerSample: 8,
    samplesPerPixel: 4, hasAlpha: true, isPlanar: false, colorSpaceName: .deviceRGB, bytesPerRow: 0,
    bitsPerPixel: 0)!
NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)

// Keycap-coloured tile
let tile = NSRect(x: size * 0.08, y: size * 0.08, width: size * 0.84, height: size * 0.84)
let tilePath = NSBezierPath(roundedRect: tile, xRadius: size * 0.19, yRadius: size * 0.19)
NSGradient(
    starting: NSColor(red: 0.74, green: 0.56, blue: 0.86, alpha: 1),
    ending: NSColor(red: 0.50, green: 0.33, blue: 0.68, alpha: 1))!.draw(in: tilePath, angle: -90)

// The screen, in the keyboard's 320:172 proportion
let w = size * 0.62, h = w * 172 / 320
let screen = NSRect(x: (size - w) / 2, y: (size - h) / 2, width: w, height: h)
NSColor(white: 0.06, alpha: 1).setFill()
NSBezierPath(roundedRect: screen, xRadius: size * 0.035, yRadius: size * 0.035).fill()

// Three lines of "text" on the screen
NSColor(red: 0.30, green: 0.90, blue: 0.92, alpha: 1).setFill()
for (i, frac) in [0.72, 0.5, 0.6].enumerated() {
    let lh = h * 0.12
    let y = screen.maxY - h * 0.24 - CGFloat(i) * h * 0.26
    NSBezierPath(
        roundedRect: NSRect(x: screen.minX + w * 0.1, y: y, width: w * 0.8 * frac, height: lh),
        xRadius: lh / 2, yRadius: lh / 2
    ).fill()
}

NSGraphicsContext.current?.flushGraphics()
try! rep.representation(using: .png, properties: [:])!.write(to: URL(fileURLWithPath: out))
