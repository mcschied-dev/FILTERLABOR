import AppKit
let path = URL(fileURLWithPath: CommandLine.arguments[1])
for size in [16,32,128,256,512] {
    for scale in [1,2] {
        let n = size * scale
        let image = NSImage(size: NSSize(width: n, height: n))
        image.lockFocus()
        let t = NSAffineTransform()
        t.scale(by: CGFloat(n) / 1024)
        t.concat()
        let box = NSBezierPath(roundedRect: NSRect(x: 86, y: 86, width: 852, height: 852), xRadius: 186, yRadius: 186)
        NSGradient(starting: NSColor(srgbRed: 0.19, green: 0.31, blue: 0.29, alpha: 1), ending: NSColor(srgbRed: 0.03, green: 0.09, blue: 0.1, alpha: 1))!.draw(in: box, angle: -90)
        let heights: [CGFloat] = [135,285,470,330,200,345,135]
        for (i,h) in heights.enumerated() {
            (i < 4 ? NSColor(srgbRed: 1, green: 0.43, blue: 0.17, alpha: 1) : NSColor(srgbRed: 0.6, green: 0.94, blue: 0.82, alpha: 1)).setFill()
            NSBezierPath(roundedRect: NSRect(x: 208 + CGFloat(i)*90, y: 550-h/2, width: 68, height: h), xRadius: 34, yRadius: 34).fill()
        }
        NSColor.white.withAlphaComponent(0.7).setFill()
        NSBezierPath(roundedRect: NSRect(x: 310, y: 206, width: 404, height: 32), xRadius: 16, yRadius: 16).fill()
        image.unlockFocus()
        let fn = "icon_\(size)x\(size)" + (scale == 2 ? "@2x" : "") + ".png"
        try NSBitmapImageRep(data: image.tiffRepresentation!)!.representation(using: .png, properties: [:])!.write(to: path.appendingPathComponent(fn))
    }
}
