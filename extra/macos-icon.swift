// macOS doesn't round app icons itself (unlike iOS): the artwork has to
// already be the rounded "squircle" shape, with some padding around it, or
// it shows as a plain square next to every other Mac app. Takes the one
// square icon shared with Linux/Windows/Android and masks it into that
// shape, for packaging into Linthesia.app's .icns (make app, make dmg).
//   swift extra/macos-icon.swift IN.png OUT.png
import AppKit

let args = CommandLine.arguments
guard args.count == 3, let image = NSImage(contentsOfFile: args[1]) else {
  FileHandle.standardError.write("usage: macos-icon.swift IN.png OUT.png\n".data(using: .utf8)!)
  exit(1)
}

let size = Int(max(image.size.width, image.size.height))
let padding = Double(size) * 0.10
let content = CGRect(x: padding, y: padding, width: Double(size) - 2 * padding, height: Double(size) - 2 * padding)
let radius = content.width * 0.22

let rep = NSBitmapImageRep(bitmapDataPlanes: nil, pixelsWide: size, pixelsHigh: size, bitsPerSample: 8,
                            samplesPerPixel: 4, hasAlpha: true, isPlanar: false,
                            colorSpaceName: .deviceRGB, bitmapFormat: [], bytesPerRow: 0, bitsPerPixel: 0)!
NSGraphicsContext.saveGraphicsState()
NSGraphicsContext.current = NSGraphicsContext(bitmapImageRep: rep)
NSBezierPath(roundedRect: content, xRadius: radius, yRadius: radius).addClip()
image.draw(in: content, from: .zero, operation: .sourceOver, fraction: 1)
NSGraphicsContext.restoreGraphicsState()

guard let data = rep.representation(using: .png, properties: [:]) else {
  FileHandle.standardError.write("couldn't encode PNG\n".data(using: .utf8)!)
  exit(1)
}
try! data.write(to: URL(fileURLWithPath: args[2]))
