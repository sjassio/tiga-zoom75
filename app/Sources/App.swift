import AppKit
import UniformTypeIdentifiers

/// Menu bar app: loads the custom screen onto the keyboard and tweaks it live —
/// send text, and set the clock's text/background colour (presets or a freely
/// picked colour) without reloading.
final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuDelegate {
    private var statusItem: NSStatusItem!
    private let statusLine = NSMenuItem(title: "Ready", action: nil, keyEquivalent: "")

    // Custom-screen (meletricks) integration. The watcher touches CoreBluetooth, so
    // it's created only when the user turns auto-reload on — the app otherwise never
    // needs its own Bluetooth (everything goes through the BLE bundle).
    private var presenceWatcher: PresenceWatcher?
    private var autoLoadItem: NSMenuItem!
    private var clearItem: NSMenuItem!
    private var meleBusy = false
    private var layoutMenu: NSMenu!
    private var durationMenu: NSMenu!
    private var timeFormatMenu: NSMenu!
    private var reminderInfo: NSMenuItem!
    private var clearReminderItem: NSMenuItem!
    /// The reminder the app last put on the keyboard (kept so it can be shown in
    /// the menu and sent again after a reload).
    private var reminder: (text: String, fire: Date)? {
        get {
            guard let t = defaults.string(forKey: "reminderText"),
                  let d = defaults.object(forKey: "reminderFire") as? Date, d > Date() else { return nil }
            return (t, d)
        }
        set {
            defaults.set(newValue?.text, forKey: "reminderText")
            defaults.set(newValue?.fire, forKey: "reminderFire")
        }
    }
    private var clock12h: Int { defaults.integer(forKey: "clock12h") }      // 0 = 24-hour, 1 = 12-hour
    // Settings live in the keyboard's RAM and are lost when it powers off, so
    // the app remembers them and re-applies them after every load.
    private let defaults = UserDefaults.standard
    private var layout: Int { defaults.integer(forKey: "kbdLayout") }   // 0 QWERTY US, 1 QWERTY UK, 2 QWERTZ DE, 3 AZERTY BE, 4 AZERTY FR
    private var duration: Int { defaults.object(forKey: "typeDuration") as? Int ?? 1 }
    private var sleepIdx: Int { defaults.object(forKey: "sleepIdx") as? Int ?? 3 }   // 0 off, 1/2/5/10 min
    private static let durations: [(String, Int, Int)] = [     // name, hold ms, fade ms
        ("Short", 150, 250), ("Normal", 350, 450), ("Long", 600, 700),
    ]
    private static let focusLengths = [5, 10, 15, 20, 25, 30, 45, 60, 90]   // chosen on the keyboard's focus page
    private var focusMin: Int { defaults.object(forKey: "focusMin") as? Int ?? 25 }
    /// Average WPM on the stats page: over 1 or 24 hours (set on the keyboard).
    private var wpmAvgHours: Int { defaults.object(forKey: "wpmAvgHours") as? Int ?? 1 }
    /// Last typing-statistics block read from the keyboard (hex), put back after a reload.
    private var statsBlob: String? {
        get { defaults.string(forKey: "statsBlob") }
        set { defaults.set(newValue, forKey: "statsBlob") }
    }
    private var restoreStats = false
    /// Type screen: show each typed letter big. 0 off, 1 clock page only, 2 every page.
    private var typeEcho: Int { defaults.object(forKey: "typeEcho") as? Int ?? 1 }
    private var typeEchoMenu: NSMenu!
    /// Menu order (tag) -> firmware value.
    private static let typeEchoChoices: [(String, Int)] = [("Clock Page Only", 1), ("All Pages", 2), ("Off", 0)]
    private var lastTimeSync = Date.distantPast
    private var backupTimer: Timer?
    private var pendingVars: [String: String] = [:]
    private var hasMessage = false

    // Live colour state. Colours are poked over BLE; while one poke runs, newer
    // picks are coalesced into these "pending" slots and sent when it finishes,
    // so dragging the colour sliders converges on the final colour.
    private var pendingFgRGB: UInt16?
    private var pendingBgRGB: UInt16?
    private var lastFgRGB: UInt16 = 0xFFFF {  // default White
        didSet { defaults.set(Int(lastFgRGB), forKey: "clockFg") }
    }
    private var lastBgRGB: UInt16 = 0x0842 {  // default Near Black
        didSet { defaults.set(Int(lastBgRGB), forKey: "clockBg") }
    }

    private var lastResult = "Ready" {
        didSet { statusLine.title = lastResult }
    }

    func applicationDidFinishLaunching(_ notification: Notification) {
        statusItem = NSStatusBar.system.statusItem(withLength: NSStatusItem.variableLength)
        let image = NSImage(systemSymbolName: "keyboard", accessibilityDescription: "Tiga Display")
        image?.isTemplate = true
        statusItem.button?.image = image

        // The layout list grew from 3 to 5 entries; move a saved choice over once.
        if !defaults.bool(forKey: "layoutListV2") {
            let old = defaults.integer(forKey: "kbdLayout")
            if old == 1 || old == 2 { defaults.set(old + 2, forKey: "kbdLayout") }
            defaults.set(true, forKey: "layoutListV2")
        }
        if let v = defaults.object(forKey: "clockFg") as? Int { lastFgRGB = UInt16(truncatingIfNeeded: v) }
        if let v = defaults.object(forKey: "clockBg") as? Int { lastBgRGB = UInt16(truncatingIfNeeded: v) }

        let menu = NSMenu()
        menu.delegate = self
        menu.autoenablesItems = false
        statusLine.isEnabled = false
        menu.addItem(statusLine)

        // Message under the clock
        menu.addItem(.separator())
        menu.addItem(item("Show Message…", #selector(sendOwnText), key: "t", symbol: "text.bubble"))
        clearItem = item("Clear Message", #selector(clearOwnText), symbol: "xmark.circle")
        menu.addItem(clearItem)

        // Reminder: a word that takes over the screen at a set time.
        menu.addItem(.separator())
        reminderInfo = NSMenuItem(title: "No reminder", action: nil, keyEquivalent: "")
        reminderInfo.isEnabled = false
        menu.addItem(reminderInfo)
        menu.addItem(item("Set Reminder…", #selector(setReminder), key: "r", symbol: "bell"))
        clearReminderItem = item("Clear Reminder", #selector(clearReminder), symbol: "bell.slash")
        menu.addItem(clearReminderItem)

        // Clock colours: one window with a live preview; sent on Save.
        menu.addItem(.separator())
        menu.addItem(item("Colors…", #selector(openColors), symbol: "paintpalette"))

        // Clock: 24-hour or 12-hour (AM/PM).
        timeFormatMenu = choiceSubmenu(["24-hour", "12-hour (AM/PM)"], #selector(pickTimeFormat(_:)))
        let timeItem = item("Time Format", nil, symbol: "clock")
        timeItem.submenu = timeFormatMenu
        menu.addItem(timeItem)

        // Typing echo: which letters the keys show, and how long they stay.
        menu.addItem(.separator())
        layoutMenu = choiceSubmenu(["QWERTY US", "QWERTY UK", "QWERTZ DE", "AZERTY BE", "AZERTY FR"], #selector(pickLayout(_:)))
        let layoutItem = item("Keyboard Layout", nil, symbol: "keyboard")
        layoutItem.submenu = layoutMenu
        menu.addItem(layoutItem)
        durationMenu = choiceSubmenu(Self.durations.map { $0.0 }, #selector(pickDuration(_:)))
        typeEchoMenu = choiceSubmenu(Self.typeEchoChoices.map { $0.0 }, #selector(pickTypeEcho(_:)))
        let typeEchoItem = item("Show Typed Letters", nil, symbol: "character.cursor.ibeam")
        typeEchoItem.submenu = typeEchoMenu
        menu.addItem(typeEchoItem)
        let durationItem = item("Fade Effect", nil, symbol: "timer")
        durationItem.submenu = durationMenu
        menu.addItem(durationItem)
        menu.addItem(item("Sync Time Now", #selector(syncTimeNow), symbol: "clock.arrow.circlepath"))

        // Getting the custom screen onto the keyboard (needed after each power-on).
        menu.addItem(.separator())
        menu.addItem(item("Reload Screen", #selector(loadOwnScreen), key: "l", symbol: "arrow.clockwise"))
        autoLoadItem = item("Reload Automatically on Connect", #selector(toggleAutoLoad(_:)))
        autoLoadItem.state = .off
        menu.addItem(autoLoadItem)

        menu.addItem(.separator())
        menu.addItem(item("Open Log", #selector(openLog)))
        menu.addItem(NSMenuItem(title: "Quit Tiga Display", action: #selector(NSApplication.terminate(_:)), keyEquivalent: "q"))
        statusItem.menu = menu
        if !Mele.installed {
            lastResult = "Not installed yet: run install.sh first"
        }
        backupTimer = Timer.scheduledTimer(withTimeInterval: 30 * 60, repeats: true) { [weak self] _ in
            self?.periodicSync()
        }
        log("menu bar app started")
    }

    private func item(_ title: String, _ action: Selector?, key: String = "", symbol: String? = nil) -> NSMenuItem {
        let it = NSMenuItem(title: title, action: action, keyEquivalent: key)
        it.target = self
        if let symbol { it.image = NSImage(systemSymbolName: symbol, accessibilityDescription: nil) }
        return it
    }

    // MARK: Menu state

    func menuNeedsUpdate(_ menu: NSMenu) {
        statusLine.title = lastResult
        for it in layoutMenu.items { it.state = it.tag == layout ? .on : .off }
        for it in durationMenu.items { it.state = it.tag == duration ? .on : .off }
        for it in typeEchoMenu.items { it.state = Self.typeEchoChoices[it.tag].1 == typeEcho ? .on : .off }
        if let r = reminder {
            let f = DateFormatter()
            f.dateFormat = "HH:mm"
            reminderInfo.title = "Reminder at \(f.string(from: r.fire)): \(r.text)"
        } else {
            reminderInfo.title = "No reminder"
        }
        clearReminderItem.isEnabled = reminder != nil
        for it in timeFormatMenu.items { it.state = it.tag == clock12h ? .on : .off }
    }

    private func choiceSubmenu(_ titles: [String], _ action: Selector) -> NSMenu {
        let sub = NSMenu()
        sub.autoenablesItems = false
        for (i, title) in titles.enumerated() {
            let it = NSMenuItem(title: title, action: action, keyEquivalent: "")
            it.target = self
            it.tag = i
            sub.addItem(it)
        }
        return sub
    }

    // MARK: Typing settings

    @objc private func pickLayout(_ sender: NSMenuItem) {
        defaults.set(sender.tag, forKey: "kbdLayout")
        queueVars(layoutVars())
    }

    @objc private func pickDuration(_ sender: NSMenuItem) {
        defaults.set(sender.tag, forKey: "typeDuration")
        queueVars(durationVars())
    }

    @objc private func pickTypeEcho(_ sender: NSMenuItem) {
        defaults.set(Self.typeEchoChoices[sender.tag].1, forKey: "typeEcho")
        queueVars(["g_type_echo": "\(typeEcho):u8"])
    }

    @objc private func syncTimeNow() {
        guard !meleBusy else { lastResult = "Busy — try again in a moment"; return }
        meleBusy = true
        lastResult = "Syncing time…"
        Mele.setTime { [weak self] ok, msg in
            guard let self else { return }
            self.meleBusy = false
            if ok { self.lastTimeSync = Date() }
            self.lastResult = ok ? msg : "Time sync failed: \(msg)"
            self.flushColors()
            self.flushVars()
        }
    }

    /// Every 30 minutes, while idle: read settings and statistics back (so a
    /// power-off loses at most half an hour of counts) and, every 6 hours,
    /// set the keyboard's clock. Does nothing when the keyboard is out of reach.
    private func periodicSync() {
        guard Mele.installed, !meleBusy else { return }
        meleBusy = true
        Mele.getVars { [weak self] vars, stats in
            guard let self else { return }
            self.adopt(vars)
            if let stats { self.statsBlob = stats }
            guard !vars.isEmpty, Date().timeIntervalSince(self.lastTimeSync) > 6 * 3600 else {
                self.meleBusy = false
                self.flushColors(); self.flushVars()
                return
            }
            Mele.setTime { ok, _ in
                if ok { self.lastTimeSync = Date() }
                self.meleBusy = false
                self.flushColors(); self.flushVars()
            }
        }
    }

    @objc private func pickTimeFormat(_ sender: NSMenuItem) {
        defaults.set(sender.tag, forKey: "clock12h")
        queueVars(["g_clock_12h": "\(clock12h):u8"])
    }

    private func layoutVars() -> [String: String] { ["g_kbd_layout": "\(layout):u8"] }

    private func durationVars() -> [String: String] {
        let d = Self.durations[min(max(duration, 0), Self.durations.count - 1)]
        return ["g_type_hold_ms": "\(d.1):u16", "g_type_fade_ms": "\(d.2):u16"]
    }

    /// Everything the app remembers, for re-applying after a load.
    private func allVars() -> [String: String] {
        var v = layoutVars()
        v.merge(durationVars()) { _, new in new }
        v["g_clock_fg"] = "\(lastFgRGB):u16"
        v["g_clock_bg"] = "\(lastBgRGB):u16"
        v["g_clock_12h"] = "\(clock12h):u8"
        v["g_sleep_idx"] = "\(sleepIdx):u8"
        v["g_focus_min"] = "\(focusMin):u8"
        v["g_type_echo"] = "\(typeEcho):u8"
        v["g_wpm_avg_hours"] = "\(wpmAvgHours):u8"
        return v
    }

    /// Queue settings and send them; newer values for the same setting win.
    private func queueVars(_ vars: [String: String]) {
        pendingVars.merge(vars) { _, new in new }
        flushVars()
    }

    private var resendReminder = false

    private func flushVars() {
        if !meleBusy, pendingVars.isEmpty, restoreStats {
            restoreStats = false
            if let blob = statsBlob {
                meleBusy = true
                Mele.setStats(blob) { [weak self] _, msg in
                    guard let self else { return }
                    self.meleBusy = false
                    log(msg)
                    self.flushColors()
                    self.flushVars()
                }
                return
            }
        }
        if !meleBusy, pendingVars.isEmpty, resendReminder {
            resendReminder = false
            if let r = reminder { sendReminder(text: r.text, fire: r.fire) }
            return
        }
        guard !meleBusy, !pendingVars.isEmpty else { return }
        let vars = pendingVars
        pendingVars = [:]
        meleBusy = true
        lastResult = "Applying settings…"
        Mele.setVars(vars.map { "\($0.key)=\($0.value)" }.sorted()) { [weak self] ok, msg in
            guard let self else { return }
            self.meleBusy = false
            self.lastResult = ok ? msg : "Settings failed: \(msg)"
            self.flushColors()
            self.flushVars()
        }
    }

    // MARK: Actions

    @objc private func openLog() { NSWorkspace.shared.open(Mele.runnerLog) }

    @objc private func loadOwnScreen() {
        guard !meleBusy else { lastResult = "Busy — try again in a moment"; return }
        meleBusy = true
        lastResult = "Loading screen… (can take a minute)"
        // Don't let advertising changes during the load retrigger auto-reload.
        presenceWatcher?.suppressUntil = Date().addingTimeInterval(150)
        // Settings may have been changed on the keyboard's own settings page:
        // take those over first, so the reload does not undo them.
        Mele.getVars { [weak self] vars, stats in
            self?.adopt(vars)
            if let stats { self?.statsBlob = stats }
            self?.loadScreenNow()
        }
    }

    /// Save settings read back from the keyboard as the app's own.
    private func adopt(_ v: [String: Int]) {
        guard !v.isEmpty else { return }
        if let x = v["g_kbd_layout"] { defaults.set(x, forKey: "kbdLayout") }
        if let x = v["g_clock_12h"] { defaults.set(x, forKey: "clock12h") }
        if let x = v["g_sleep_idx"] { defaults.set(x, forKey: "sleepIdx") }
        if let x = v["g_type_echo"] { defaults.set(x, forKey: "typeEcho") }
        if let x = v["g_wpm_avg_hours"], x == 1 || x == 24 { defaults.set(x, forKey: "wpmAvgHours") }
        if let x = v["g_focus_min"], Self.focusLengths.contains(x) { defaults.set(x, forKey: "focusMin") }
        if let x = v["g_type_hold_ms"], let i = Self.durations.firstIndex(where: { $0.1 == x }) {
            defaults.set(i, forKey: "typeDuration")
        }
        if let x = v["g_clock_fg"] { lastFgRGB = UInt16(truncatingIfNeeded: x) }
        if let x = v["g_clock_bg"] { lastBgRGB = UInt16(truncatingIfNeeded: x) }
    }

    private func loadScreenNow() {
        Mele.loadScreen { [weak self] ok, msg in
            guard let self else { return }
            self.meleBusy = false
            self.lastResult = ok ? "Screen loaded" : "Load failed: \(msg)"
            if ok {
                self.hasMessage = false
                self.pendingVars = self.allVars()
                self.restoreStats = true
                self.resendReminder = true
                self.lastTimeSync = Date()        // the loader sets the clock
            }
            self.presenceWatcher?.suppressUntil = Date().addingTimeInterval(30)
            self.flushColors()
            self.flushVars()
        }
    }

    @objc private func sendOwnText() {
        guard let text = prompt(
            title: "Show a message",
            info: "Appears under the clock right away. Up to 63 characters.")
        else { return }
        setMessage(text)
    }

    @objc private func clearOwnText() { setMessage("") }

    private func setMessage(_ text: String) {
        guard !meleBusy else { lastResult = "Busy — try again in a moment"; return }
        meleBusy = true
        lastResult = text.isEmpty ? "Clearing message…" : "Sending message…"
        Mele.setText(text) { [weak self] ok, msg in
            guard let self else { return }
            self.meleBusy = false
            self.lastResult = ok ? msg : "Message failed: \(msg)"
            if ok { self.hasMessage = !text.isEmpty }
            self.flushColors()
            self.flushVars()
        }
    }

    // MARK: Reminder

    @objc private func setReminder() {
        let alert = NSAlert()
        alert.messageText = "Set a reminder"
        alert.informativeText = "At this time the keyboard screen switches to the word. Press Esc on the keyboard to dismiss it."
        alert.addButton(withTitle: "Set")
        alert.addButton(withTitle: "Cancel")
        let field = NSTextField(frame: NSRect(x: 0, y: 34, width: 300, height: 24))
        field.placeholderString = "Word or short text"
        let picker = NSDatePicker(frame: NSRect(x: 0, y: 0, width: 110, height: 26))
        picker.datePickerStyle = .textFieldAndStepper
        picker.datePickerElements = [.hourMinute]
        picker.dateValue = Date().addingTimeInterval(15 * 60)
        let box = NSView(frame: NSRect(x: 0, y: 0, width: 300, height: 60))
        box.addSubview(field)
        box.addSubview(picker)
        alert.accessoryView = box
        alert.window.initialFirstResponder = field
        NSApp.activate(ignoringOtherApps: true)
        guard alert.runModal() == .alertFirstButtonReturn else { return }
        let text = field.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
        guard !text.isEmpty else { return }

        // The picker gives a time of day; use its next occurrence.
        let cal = Calendar.current
        let hm = cal.dateComponents([.hour, .minute], from: picker.dateValue)
        guard let fire = cal.nextDate(after: Date(), matching: hm, matchingPolicy: .nextTime) else { return }
        sendReminder(text: text, fire: fire)
    }

    @objc private func clearReminder() { sendReminder(text: nil, fire: nil) }

    private func sendReminder(text: String?, fire: Date?) {
        guard !meleBusy else { lastResult = "Busy — try again in a moment"; return }
        meleBusy = true
        lastResult = text == nil ? "Clearing reminder…" : "Sending reminder…"
        let hm = fire.map { Calendar.current.dateComponents([.hour, .minute], from: $0) }
        Mele.setReminder(text: text, hour: hm?.hour ?? 0, minute: hm?.minute ?? 0) { [weak self] ok, msg in
            guard let self else { return }
            self.meleBusy = false
            self.lastResult = ok ? msg : "Reminder failed: \(msg)"
            if ok {
                if let text, let fire { self.reminder = (text, fire) } else { self.reminder = nil }
            }
            self.flushColors()
            self.flushVars()
        }
    }

    // MARK: Colour controls

    private var colorsWindow: ColorsWindowController?

    @objc private func openColors() {
        if colorsWindow == nil {
            colorsWindow = ColorsWindowController(
                fg: lastFgRGB, bg: lastBgRGB,
                onSave: { [weak self] fg, bg in
                    guard let self else { return }
                    self.lastFgRGB = fg
                    self.lastBgRGB = bg
                    self.pokeColor(fg: fg, bg: bg)
                },
                onClose: { [weak self] in self?.colorsWindow = nil })
        }
        colorsWindow?.show()
    }

    /// Queue a colour and send it. While a poke is in flight, newer picks
    /// overwrite the pending slot and are sent once it completes.
    private func pokeColor(fg: UInt16?, bg: UInt16?) {
        if let fg { pendingFgRGB = fg }
        if let bg { pendingBgRGB = bg }
        flushColors()
    }

    private func flushColors() {
        guard !meleBusy else { return }
        guard pendingFgRGB != nil || pendingBgRGB != nil else { return }
        let fg = pendingFgRGB, bg = pendingBgRGB
        pendingFgRGB = nil; pendingBgRGB = nil
        meleBusy = true
        lastResult = "Sending color…"
        Mele.setColor(fgRGB: fg, bgRGB: bg) { [weak self] _, msg in
            guard let self else { return }
            self.meleBusy = false
            self.lastResult = msg
            self.flushColors()   // send anything picked while we were busy
            self.flushVars()
        }
    }

    @objc private func toggleAutoLoad(_ sender: NSMenuItem) {
        if presenceWatcher == nil {
            let w = PresenceWatcher()
            w.onFreshAppearance = { [weak self] in
                guard let self, !self.meleBusy else { return }
                log("keyboard appeared — reloading screen")
                self.loadOwnScreen()
            }
            presenceWatcher = w
        }
        presenceWatcher!.enabled.toggle()
        sender.state = presenceWatcher!.enabled ? .on : .off
        log("auto-load \(presenceWatcher!.enabled ? "on" : "off")")
    }

    // MARK: Dialog

    private func prompt(title: String, info: String) -> String? {
        let alert = NSAlert()
        alert.messageText = title
        alert.informativeText = info
        alert.addButton(withTitle: "Show")
        alert.addButton(withTitle: "Cancel")
        let field = NSTextField(frame: NSRect(x: 0, y: 0, width: 300, height: 24))
        field.placeholderString = "Message"
        alert.accessoryView = field
        alert.window.initialFirstResponder = field
        NSApp.activate(ignoringOtherApps: true)
        guard alert.runModal() == .alertFirstButtonReturn else { return nil }
        let text = field.stringValue.trimmingCharacters(in: .whitespacesAndNewlines)
        return text.isEmpty ? nil : text
    }
}
