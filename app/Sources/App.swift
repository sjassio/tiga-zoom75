import AppKit
import UniformTypeIdentifiers

/// Menu bar app: loads the custom screen onto the keyboard and tweaks it live —
/// change the settings, and set the clock's text/background colour (presets or a freely
/// picked colour) without reloading.
final class AppDelegate: NSObject, NSApplicationDelegate, NSMenuDelegate {
    private var statusItem: NSStatusItem!
    private let statusLine = NSMenuItem(title: "Ready", action: nil, keyEquivalent: "")

    // Custom-screen (meletricks) integration. The watcher touches CoreBluetooth, so
    // it's created only when the user turns auto-reload on — the app otherwise never
    // needs its own Bluetooth (everything goes through the BLE bundle).
    private var presenceWatcher: PresenceWatcher?
    private var autoLoadItem: NSMenuItem!
    private var meleBusy = false
    private var layoutMenu: NSMenu!
    private var durationMenu: NSMenu!
    private var timeFormatMenu: NSMenu!
    private var clock12h: Int { defaults.integer(forKey: "clock12h") }      // 0 = 24-hour, 1 = 12-hour
    // Settings live in the keyboard's RAM and are lost when it powers off, so
    // the app remembers them and re-applies them after every load.
    // Each keyboard has its own set, so one never gets the other's settings or
    // stats; the Zoom75 TIGA's is the app's standard one.
    private var defaults = UserDefaults.standard
    private var boardMenu: NSMenu!
    private var layout: Int { defaults.integer(forKey: "kbdLayout") }   // 0 QWERTY US, 1 QWERTY UK, 2 QWERTZ DE, 3 AZERTY BE, 4 AZERTY FR
    private var duration: Int { defaults.object(forKey: "typeDuration") as? Int ?? 1 }
    private var sleepIdx: Int { defaults.object(forKey: "sleepIdx") as? Int ?? 3 }   // 0 off, 1/2/5/10 min
    private static let durations: [(String, Int, Int)] = [     // name, hold ms, fade ms
        ("Short", 150, 250), ("Normal", 350, 450), ("Long", 600, 700), ("Off", 400, 0),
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
        if let key = UserDefaults.standard.string(forKey: "board"),
           let board = Mele.boards.first(where: { $0.key == key }) {
            Mele.board = board
            defaults = Self.defaults(for: board)
        }
        loadSavedColors()

        let menu = NSMenu()
        menu.delegate = self
        menu.autoenablesItems = false
        statusLine.isEnabled = false
        menu.addItem(statusLine)

        // Which keyboard everything below applies to.
        menu.addItem(.separator())
        boardMenu = choiceSubmenu(Mele.boards.map { $0.title }, #selector(pickBoard(_:)))
        let boardItem = item("Keyboard", nil, symbol: "keyboard.badge.ellipsis")
        boardItem.submenu = boardMenu
        menu.addItem(boardItem)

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
        for it in boardMenu.items { it.state = Mele.boards[it.tag] == Mele.board ? .on : .off }
        for it in layoutMenu.items { it.state = it.tag == layout ? .on : .off }
        for it in durationMenu.items { it.state = it.tag == duration ? .on : .off }
        for it in typeEchoMenu.items { it.state = Self.typeEchoChoices[it.tag].1 == typeEcho ? .on : .off }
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

    // MARK: Keyboard

    private static func defaults(for board: Mele.Board) -> UserDefaults {
        board == Mele.boards[0] ? .standard : UserDefaults(suiteName: "local.tiga-display.\(board.key)") ?? .standard
    }

    private func loadSavedColors() {
        lastFgRGB = UInt16(truncatingIfNeeded: defaults.object(forKey: "clockFg") as? Int ?? 0xFFFF)
        lastBgRGB = UInt16(truncatingIfNeeded: defaults.object(forKey: "clockBg") as? Int ?? 0x0842)
    }

    @objc private func pickBoard(_ sender: NSMenuItem) { switchBoard(to: Mele.boards[sender.tag]) }

    /// Work with another keyboard from now on. Only while idle: a running tool
    /// reports back about the keyboard it was started for.
    private func switchBoard(to board: Mele.Board) {
        guard board != Mele.board else { return }
        guard !meleBusy else { lastResult = "Busy — try again in a moment"; return }
        colorsWindow?.close()
        pendingVars = [:]
        pendingFgRGB = nil
        pendingBgRGB = nil
        restoreStats = false
        lastTimeSync = .distantPast
        Mele.board = board
        defaults = Self.defaults(for: board)
        UserDefaults.standard.set(board.key, forKey: "board")
        loadSavedColors()
        lastResult = "Keyboard: \(board.title)"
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
        if let x = defaults.object(forKey: "saver") as? Int { v["g_saver"] = "\(x):u8" }   // once read back
        if let x = defaults.object(forKey: "pet") as? Int { v["g_pet"] = "\(x):u8" }
        if let x = defaults.object(forKey: "pagesOff") as? Int { v["g_pages_off"] = "\(x):u8" }
        return v
    }

    /// Queue settings and send them; newer values for the same setting win.
    private func queueVars(_ vars: [String: String]) {
        pendingVars.merge(vars) { _, new in new }
        flushVars()
    }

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

    @objc private func loadOwnScreen() { reloadScreen(onlyIfStock: false) }

    /// `onlyIfStock`: leave a keyboard alone that still runs our screen (it was
    /// out of reach, not switched off). Reloading it would ask on the keyboard.
    private func reloadScreen(onlyIfStock: Bool) {
        guard !meleBusy else { lastResult = "Busy — try again in a moment"; return }
        meleBusy = true
        lastResult = "Loading screen… (press Fn+Enter or type your PIN if the keyboard asks)"
        // Don't let advertising changes during the load retrigger auto-reload.
        presenceWatcher?.suppressUntil = Date().addingTimeInterval(150)
        // Settings may have been changed on the keyboard's own settings page:
        // take those over first, so the reload does not undo them.
        Mele.getVars { [weak self] vars, stats in
            self?.adopt(vars)
            if let stats { self?.statsBlob = stats }
            if onlyIfStock, !vars.isEmpty {
                guard let self else { return }
                self.meleBusy = false
                self.lastResult = "Screen is already running"
                self.presenceWatcher?.suppressUntil = Date().addingTimeInterval(30)
                self.flushColors()
                self.flushVars()
                return
            }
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
        if let x = v["g_saver"] { defaults.set(x, forKey: "saver") }
        if let x = v["g_pet"] { defaults.set(x, forKey: "pet") }
        if let x = v["g_pages_off"] { defaults.set(x, forKey: "pagesOff") }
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
                self.pendingVars = self.allVars()
                self.restoreStats = true
                self.lastTimeSync = Date()        // the loader sets the clock
            }
            self.presenceWatcher?.suppressUntil = Date().addingTimeInterval(30)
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
            w.onFreshAppearance = { [weak self] board in
                guard let self, !self.meleBusy else { return }
                log("\(board.title) appeared — reloading screen")
                self.switchBoard(to: board)
                self.reloadScreen(onlyIfStock: true)
            }
            presenceWatcher = w
        }
        presenceWatcher!.enabled.toggle()
        sender.state = presenceWatcher!.enabled ? .on : .off
        log("auto-load \(presenceWatcher!.enabled ? "on" : "off")")
    }
}
