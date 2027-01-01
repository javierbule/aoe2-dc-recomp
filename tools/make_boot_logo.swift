import AppKit

// Generate a 320x90 PNG; reduce to <=128 colors before encoding with makeip.
guard CommandLine.arguments.count == 3,
      let photo = NSImage(contentsOfFile: CommandLine.arguments[1]) else {
    fatalError("Usage: swift tools/make_boot_logo.swift photo output.png")
}
// A fixed bitmap avoids doubling the BIOS image on Retina displays.
guard let bitmap = NSBitmapImageRep(
    bitmapDataPlanes: nil, pixelsWide: 320, pixelsHigh: 90,
    bitsPerSample: 8, samplesPerPixel: 4, hasAlpha: true,
    isPlanar: false, colorSpaceName: .deviceRGB,
    bytesPerRow: 0, bitsPerPixel: 0),
    let context = NSGraphicsContext(bitmapImageRep: bitmap) else {
    fatalError("Cannot create boot logo bitmap")
}
NSGraphicsContext.saveGraphicsState()
NSGraphicsContext.current = context
NSColor.white.setFill()
NSRect(x: 0, y: 0, width: 320, height: 90).fill()
photo.draw(in: NSRect(x: 10, y: 10, width: 70, height: 70))
let credit = "Desarrollado por @JavierBule" as NSString
credit.draw(at: NSPoint(x: 97, y: 61), withAttributes: [
    .font: NSFont.systemFont(ofSize: 14),
    .foregroundColor: NSColor.black
])
let title = "Age of Empires II" as NSString
title.draw(at: NSPoint(x: 97, y: 35), withAttributes: [
    .font: NSFont.systemFont(ofSize: 18, weight: .semibold),
    .foregroundColor: NSColor.black
])
// The version is written only in the Builder.
let root = URL(fileURLWithPath: #filePath).deletingLastPathComponent().deletingLastPathComponent()
let source = try String(contentsOf: root.appendingPathComponent("builder/aoe2dc_builder/__init__.py"), encoding: .utf8)
guard let line = source.split(separator: "\n").first(where: { $0.hasPrefix("__version__ = '") }) else {
    fatalError("No version in the Builder")
}
let version = "Versi\u{f3}n \(line.split(separator: "'")[1])" as NSString
version.draw(at: NSPoint(x: 97, y: 13), withAttributes: [
    .font: NSFont.systemFont(ofSize: 14),
    .foregroundColor: NSColor.black
])
NSGraphicsContext.restoreGraphicsState()
guard let png = bitmap.representation(using: .png, properties: [:]) else {
    fatalError("Cannot encode boot logo")
}
try png.write(to: URL(fileURLWithPath: CommandLine.arguments[2]))
