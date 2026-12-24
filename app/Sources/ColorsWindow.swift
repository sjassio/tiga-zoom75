import AppKit

/// RGB565 (5-6-5) from an NSColor, via sRGB — the colour format the display uses.
func rgb565(from color: NSColor) -> UInt16 {
    let c = color.usingColorSpace(.sRGB) ?? color
    let r = UInt16((c.redComponent * 31).rounded())
    let g = UInt16((c.greenComponent * 63).rounded())
    let b = UInt16((c.blueComponent * 31).rounded())
    return (r << 11) | (g << 5) | b
}

func nsColor(fromRGB565 v: UInt16) -> NSColor {
    let r = CGFloat((v >> 11) & 0x1F) / 31.0
    let g = CGFloat((v >> 5) & 0x3F) / 63.0
    let b = CGFloat(v & 0x1F) / 31.0
    return NSColor(srgbRed: r, green: g, blue: b, alpha: 1)
}

/// A drawing of the keyboard's clock screen (320×172) in the chosen colours.
final class ClockPreviewView: NSView {
    var fg: UInt16 = 0xFFFF { didSet { needsDisplay = true } }
    var bg: UInt16 = 0x0842 { didSet { needsDisplay = true } }
    override var isFlipped: Bool { true }

    override func draw(_ dirtyRect: NSRect) {
        let ink = nsColor(fromRGB565: fg)
        let rect = bounds
        let path = NSBezierPath(roundedRect: rect, xRadius: 8, yRadius: 8)
        nsColor(fromRGB565: bg).setFill()
        path.fill()
        NSColor.separatorColor.setStroke()
        path.lineWidth = 1
        path.stroke()

        let now = Date()
        let cal = Calendar.current
        let c = cal.dateComponents([.year, .month, .day, .hour, .minute], from: now)
        let small = NSFont.systemFont(ofSize: 12, weight: .medium)
        let smallAttrs: [NSAttributedString.Key: Any] = [.font: small, .foregroundColor: ink]

        // date, top-left
        ("\(c.year ?? 2026)-\(c.month ?? 1)-\(c.day ?? 1)" as NSString)
            .draw(at: NSPoint(x: 8, y: 7), withAttributes: smallAttrs)

        // battery icon + percentage, top-right
        let pct = "100%" as NSString
        let pw = pct.size(withAttributes: smallAttrs).width
        let px = rect.width - 8 - pw
        pct.draw(at: NSPoint(x: px, y: 7), withAttributes: smallAttrs)
        let body = NSRect(x: px - 6 - 23, y: 10.5, width: 20, height: 9)
        ink.setStroke()
        let outline = NSBezierPath(rect: body)
        outline.lineWidth = 1
        outline.stroke()
        ink.setFill()
        NSBezierPath(rect: body.insetBy(dx: 2, dy: 2)).fill()
        NSBezierPath(rect: NSRect(x: body.maxX + 1, y: body.midY - 2, width: 2, height: 4)).fill()

        // big clock, centred and a touch low
        let big = NSFont.systemFont(ofSize: 62, weight: .semibold)
        let time = String(format: "%02d:%02d", c.hour ?? 0, c.minute ?? 0) as NSString
        let bigAttrs: [NSAttributedString.Key: Any] = [.font: big, .foregroundColor: ink]
        let ts = time.size(withAttributes: bigAttrs)
        time.draw(at: NSPoint(x: (rect.width - ts.width) / 2, y: (rect.height - ts.height) / 2 + 10),
                  withAttributes: bigAttrs)
    }
}

/// "Colors…" window: pick text and background colour (presets or free), see
/// them on a preview of the clock screen, and only send them on Save.
final class ColorsWindowController: NSObject, NSWindowDelegate {
    private let window: NSWindow
    private let preview = ClockPreviewView(frame: NSRect(x: 20, y: 0, width: 320, height: 172))
    private let fgWell = NSColorWell()
    private let bgWell = NSColorWell()
    private let onSave: (UInt16, UInt16) -> Void
    private let onClose: () -> Void

    init(fg: UInt16, bg: UInt16,
         onSave: @escaping (UInt16, UInt16) -> Void, onClose: @escaping () -> Void) {
        self.onSave = onSave
        self.onClose = onClose
        window = NSWindow(contentRect: NSRect(x: 0, y: 0, width: 360, height: 372),
                          styleMask: [.titled, .closable], backing: .buffered, defer: false)
        super.init()
        window.title = "Clock Colors"
        window.isReleasedWhenClosed = false
        window.delegate = self
        guard let content = window.contentView else { return }

        // Laid out top-down; AppKit's origin is bottom-left.
        preview.frame.origin.y = 372 - 20 - 172
        preview.fg = fg
        preview.bg = bg
        content.addSubview(preview)

        addRow(to: content, y: 132, title: "Text", presets: Mele.fgPresets,
               well: fgWell, color: fg, presetAction: #selector(pickFg(_:)))
        addRow(to: content, y: 76, title: "Background", presets: Mele.bgPresets,
               well: bgWell, color: bg, presetAction: #selector(pickBg(_:)))

        let cancel = NSButton(title: "Cancel", target: self, action: #selector(cancel))
        cancel.bezelStyle = .rounded
        cancel.keyEquivalent = "\u{1b}"
        cancel.frame = NSRect(x: 360 - 20 - 90 - 8 - 90, y: 16, width: 90, height: 30)
        let save = NSButton(title: "Save", target: self, action: #selector(save))
        save.bezelStyle = .rounded
        save.keyEquivalent = "\r"
        save.frame = NSRect(x: 360 - 20 - 90, y: 16, width: 90, height: 30)
        content.addSubview(cancel)
        content.addSubview(save)
    }

    private func addRow(to content: NSView, y: CGFloat, title: String, presets: [(String, UInt16)],
                        well: NSColorWell, color: UInt16, presetAction: Selector) {
        let label = NSTextField(labelWithString: title)
        label.font = .systemFont(ofSize: 12, weight: .semibold)
        label.frame = NSRect(x: 20, y: y + 30, width: 200, height: 16)
        content.addSubview(label)

        var x: CGFloat = 20
        for (name, rgb) in presets {
            let b = NSButton(frame: NSRect(x: x, y: y, width: 26, height: 26))
            b.isBordered = false
            b.image = Self.swatch(nsColor(fromRGB565: rgb), size: 22)
            b.imagePosition = .imageOnly
            b.toolTip = name
            b.tag = Int(rgb)
            b.target = self
            b.action = presetAction
            content.addSubview(b)
            x += 32
        }
        well.frame = NSRect(x: 360 - 20 - 110, y: y - 1, width: 110, height: 28)
        well.color = nsColor(fromRGB565: color)
        well.target = self
        well.action = #selector(wellChanged(_:))
        well.toolTip = "Pick any color"
        content.addSubview(well)
    }

    static func swatch(_ color: NSColor, size: CGFloat) -> NSImage {
        NSImage(size: NSSize(width: size, height: size), flipped: false) { rect in
            let path = NSBezierPath(ovalIn: rect.insetBy(dx: 1, dy: 1))
            color.setFill()
            path.fill()
            NSColor.separatorColor.setStroke()
            path.lineWidth = 1
            path.stroke()
            return true
        }
    }

    func show() {
        NSApp.activate(ignoringOtherApps: true)
        window.center()
        window.makeKeyAndOrderFront(nil)
    }

    @objc private func pickFg(_ sender: NSButton) {
        let rgb = UInt16(sender.tag)
        fgWell.color = nsColor(fromRGB565: rgb)
        preview.fg = rgb
    }

    @objc private func pickBg(_ sender: NSButton) {
        let rgb = UInt16(sender.tag)
        bgWell.color = nsColor(fromRGB565: rgb)
        preview.bg = rgb
    }

    @objc private func wellChanged(_ sender: NSColorWell) {
        if sender === fgWell { preview.fg = rgb565(from: sender.color) }
        else { preview.bg = rgb565(from: sender.color) }
    }

    @objc private func save() {
        onSave(preview.fg, preview.bg)
        window.close()
    }

    @objc private func cancel() { window.close() }

    func close() { window.close() }

    func windowWillClose(_ notification: Notification) {
        fgWell.deactivate()
        bgWell.deactivate()
        NSColorPanel.shared.orderOut(nil)
        onClose()
    }
}
