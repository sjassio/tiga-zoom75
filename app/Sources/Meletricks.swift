import CoreBluetooth
import Foundation

// Integration with the screen firmware tooling. The heavy lifting (loading the
// screen into the display's RAM, writing live settings) is done by the Python tools
// the installer puts in ~/Library/Application Support/Tiga, run through the
// "Tiga BLE.app" bundle there so they get Bluetooth permission. This file
// orchestrates them: run on demand, and auto-load when the keyboard appears.

enum Mele {
    /// Everything install.sh sets up (override with the TIGA_HOME environment variable).
    static let home: String = ProcessInfo.processInfo.environment["TIGA_HOME"]
        ?? FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Application Support/Tiga").path
    static let tools = "\(home)/tools"
    static let bleApp = "\(home)/Tiga BLE.app"
    static let loaderPy = "\(tools)/tweakloader.py"

    /// A keyboard the firmware is built for. Each has its own build; the loader
    /// refuses the wrong one. Same list as firmware/tools/TweakLoader/boards.py.
    struct Board: Equatable {
        let key: String        // what the tools take as --board
        let title: String
        let bleName: String    // lower case
        /// Firmware files; the loader picks the one that fits the keyboard.
        let builds: [String]
        /// The Zoom75 TIGA has the plain file names (see tools/tiga_paths.py).
        var fileSuffix: String { key == "zoom75tiga" ? "" : "-\(key)" }
    }
    static let boards = [
        Board(key: "zoom75tiga", title: "Zoom75 TIGA", bleName: "zoom75 tiga",
              builds: ["meletricks.elf"]),
        Board(key: "zoomtkldyna", title: "Zoom TKL Dyna", bleName: "zoom tkl dyna",
              builds: ["meletricks-zoomtkldyna2.elf", "meletricks-zoomtkldyna.elf"]),
    ]
    /// The keyboard the app works with now (menu: Keyboard).
    static var board = boards[0]

    static var elfs: [String] { board.builds.map { "\(home)/firmware/\($0)" } }
    /// Copy of the ELF that is running on the keyboard. The live-settings scripts
    /// look up addresses in this one, so rebuilding `elfs` without loading them
    /// can never make them write to the wrong place.
    static var loadedElf: String { "\(home)/firmware/meletricks\(board.fileSuffix).loaded.elf" }
    /// Address of the user's own keyboard, confirmed in "Load Tiga Screen".
    /// Nothing is loaded without it: a name alone could be a neighbour's.
    static var ownAddress: String? { ownAddress(of: board) }
    static func ownAddress(of board: Board) -> String? {
        guard let text = try? String(contentsOfFile: "\(home)/device\(board.fileSuffix).txt", encoding: .utf8)
        else { return nil }
        let address = text.trimmingCharacters(in: .whitespacesAndNewlines)
        return address.isEmpty ? nil : address
    }
    static let setColorPy = "\(tools)/set_color.py"
    static let setVarPy = "\(tools)/set_var.py"
    static let getVarsPy = "\(tools)/get_vars.py"
    static let setStatsPy = "\(tools)/set_stats.py"
    static let setTimePy = "\(tools)/set_time.py"

    /// True once install.sh has set up the tools and the Bluetooth helper.
    static var installed: Bool {
        let fm = FileManager.default
        return fm.fileExists(atPath: bleApp) && fm.fileExists(atPath: loaderPy)
            && elfs.allSatisfy { fm.fileExists(atPath: $0) }
    }

    /// Clock screen colour presets as (name, RGB565) — mirror the firmware
    /// palettes, but we poke the raw colour so any value works too.
    static let fgPresets: [(String, UInt16)] = [
        ("White", 0xFFFF), ("Cyan", 0x2D13), ("Green", 0x84C0),
        ("Orange", 0xCA42), ("Violet", 0x6B98), ("Red", 0xD985),
    ]
    static let bgPresets: [(String, UInt16)] = [
        ("Near Black", 0x0842), ("Black", 0x0000), ("Slate", 0x01A8),
        ("Navy", 0x0008), ("Forest", 0x0280), ("Plum", 0x2805),
    ]

    static var runnerLog: URL {
        FileManager.default.homeDirectoryForCurrentUser
            .appendingPathComponent("Library/Logs/TigaDisplay/ble-runner.log")
    }

    /// Keep every run in history.log, like "Load Tiga Screen" does; the runner
    /// log only has the last one.
    private static func appendHistory(_ args: [String], _ text: String) {
        let url = runnerLog.deletingLastPathComponent().appendingPathComponent("history.log")
        if !FileManager.default.fileExists(atPath: url.path) { try? Data().write(to: url) }
        guard let file = try? FileHandle(forWritingTo: url) else { return }
        defer { try? file.close() }
        _ = try? file.seekToEnd()
        try? file.write(contentsOf: Data("=== \(Date()) app: \(args.joined(separator: " "))\n\(text)\n".utf8))
    }

    /// Runs a script inside the Bluetooth bundle and reports the last log line.
    /// `open -W` does not forward the child's exit code, so success is read from
    /// the runner log the bundle writes.
    private static func runBundle(_ scriptArgs: [String], done: @escaping (String) -> Void) {
        let proc = Process()
        proc.executableURL = URL(fileURLWithPath: "/usr/bin/open")
        proc.arguments = ["-W", "-n", bleApp, "--args"] + scriptArgs
        proc.terminationHandler = { _ in
            let text = (try? String(contentsOf: runnerLog, encoding: .utf8)) ?? ""
            appendHistory(scriptArgs, text)
            let tail = text
                .split(whereSeparator: \.isNewline).last.map(String.init) ?? ""
            DispatchQueue.main.async { done(tail) }
        }
        // Empty the log first: if the helper does not start, the previous run's
        // last line must not be read as this one's result.
        try? Data().write(to: runnerLog)
        do { try proc.run() } catch {
            DispatchQueue.main.async { done("could not start the loader: \(error.localizedDescription)") }
        }
    }

    static let maxAttempts = 4

    /// Load our custom screen and confirm it is actually running — in ONE
    /// bundle run. `upload --verify` re-reads the hook on the same BLE
    /// connection, so there is no second app launch, scan or reconnect (which
    /// is what made loading feel slow). Success = the log ends on "LIVE".
    /// Retries the whole load on a flaky disconnect or a hook that didn't
    /// stick, up to maxAttempts. Never two loads at once.
    static func loadScreen(attempt: Int = 1, done: @escaping (Bool, String) -> Void) {
        guard let address = ownAddress else {
            done(false, "run Load Tiga Screen once to choose your \(board.title)")
            return
        }
        runBundle([loaderPy, "upload"] + elfs
                  + ["--device", address, "--verify", "--loaded-copy", loadedElf]) { tail in
            if tail.contains("LIVE") {
                done(true, "Custom screen loaded")
            } else if tail.contains("Refused") {
                done(false, tail)       // trying again would not help
            } else if attempt < maxAttempts {
                // Disconnect, device not found, or verify failed — try again.
                DispatchQueue.main.asyncAfter(deadline: .now() + 6) {
                    loadScreen(attempt: attempt + 1, done: done)
                }
            } else if tail.contains("Done!") || tail.contains("FAILED") {
                done(false, "loaded but not started — power the keyboard off and on")
            } else {
                done(false, failureText(tail))
            }
        }
    }

    /// Check (over BLE, via the loader's `verify`) whether meletricks is live.
    static func verifyLoaded(done: @escaping (Bool) -> Void) {
        guard let address = ownAddress else { done(false); return }
        runBundle([loaderPy, "verify", loadedElf, "--device", address]) { tail in
            done(tail.contains("LIVE"))
        }
    }

    /// Set the Clock screen's text and/or background colour live, no reload.
    /// Colours are raw RGB565 values (a preset or a freely picked colour).
    static func setColor(fgRGB: UInt16? = nil, bgRGB: UInt16? = nil,
                         done: @escaping (Bool, String) -> Void) {
        var args = [setColorPy, "--board", board.key]
        if let fgRGB { args += ["--fg-rgb", String(format: "0x%04X", fgRGB)] }
        if let bgRGB { args += ["--bg-rgb", String(format: "0x%04X", bgRGB)] }
        runBundle(args) { tail in
            if tail.contains("set color") {
                done(true, "Color updated")
            } else {
                done(false, failureText(tail))
            }
        }
    }

    /// Set firmware settings live, no reload. Each entry is "name=value:type"
    /// (see tools/set_var.py).
    static func setVars(_ vars: [String], done: @escaping (Bool, String) -> Void) {
        runBundle([setVarPy, "--board", board.key] + vars) { tail in
            if tail.contains("set vars") {
                done(true, "Settings applied")
            } else {
                done(false, failureText(tail))
            }
        }
    }

    /// Read the settings back from the keyboard (they can be changed on its own
    /// settings page). Empty when it is not running our screen or is out of reach.
    /// The typing-statistics block (hex) is passed separately: it goes back
    /// onto the keyboard after a reload so the counts and records survive.
    static func getVars(done: @escaping ([String: Int], String?) -> Void) {
        runBundle([getVarsPy, "--board", board.key]) { tail in
            var out: [String: Int] = [:]
            var stats: String?
            if let line = tail.split(separator: "\n").last(where: { $0.hasPrefix("vars ") }) {
                for pair in line.dropFirst(5).split(separator: " ") {
                    let kv = pair.split(separator: "=")
                    guard kv.count == 2 else { continue }
                    if kv[0] == "stats" { stats = String(kv[1]); continue }
                    if let v = Int(kv[1]) { out[String(kv[0])] = v }
                }
            }
            done(out, stats)
        }
    }

    /// Put a saved statistics block back (after a reload).
    static func setStats(_ hex: String, done: @escaping (Bool, String) -> Void) {
        runBundle([setStatsPy, "--board", board.key, hex]) { tail in
            done(tail.contains("set stats"), tail.contains("set stats") ? "Statistics restored" : failureText(tail))
        }
    }

    /// Set the keyboard's clock to the Mac's time, no reload.
    static func setTime(done: @escaping (Bool, String) -> Void) {
        runBundle([setTimePy, "--board", board.key]) { tail in
            done(tail.contains("set time"), tail.contains("set time") ? "Time synced" : failureText(tail))
        }
    }

    private static func failureText(_ tail: String) -> String {
        if tail.contains("not found") || tail.contains("No devices match") {
            return "\(board.title) screen not found (is it on?)"
        }
        if tail.contains("disconnected") { return "connection dropped (try again)" }
        if tail.isEmpty { return "no response from the loader" }
        return tail
    }
}

/// Watches for the keyboard's display appearing on Bluetooth (a power-on / reset),
/// so the app can auto-load the custom screen. Only scans — never connects — so it
/// does not block the Python loader's own connection.
final class PresenceWatcher: NSObject, CBCentralManagerDelegate {
    private var central: CBCentralManager!
    /// When each keyboard that is present was last seen, by board key.
    private var lastSeen: [String: Date] = [:]
    /// Called once each time a display freshly appears (and auto-load is on).
    var onFreshAppearance: (Mele.Board) -> Void = { _ in }
    var enabled = false
    /// Set while a load is running (or just ran) so advertising changes during the
    /// load don't look like a fresh appearance and retrigger it.
    var suppressUntil = Date.distantPast

    override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: .main)
        Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in
            guard let self else { return }
            // No advertisement for a while → treat as gone; next sighting is fresh.
            self.lastSeen = self.lastSeen.filter { Date().timeIntervalSince($0.value) <= 6 }
        }
    }

    func centralManagerDidUpdateState(_ c: CBCentralManager) {
        if c.state == .poweredOn { c.scanForPeripherals(withServices: nil) }
    }

    func centralManager(
        _ c: CBCentralManager, didDiscover p: CBPeripheral,
        advertisementData: [String: Any], rssi RSSI: NSNumber
    ) {
        let name = ((advertisementData[CBAdvertisementDataLocalNameKey] as? String) ?? p.name)?
            .trimmingCharacters(in: .whitespaces).lowercased()
        guard let board = Mele.boards.first(where: { $0.bleName == name }),
              p.identifier.uuidString == Mele.ownAddress(of: board) else { return }
        let fresh = lastSeen[board.key] == nil
        lastSeen[board.key] = Date()
        if fresh, enabled, Date() >= suppressUntil { onFreshAppearance(board) }
    }
}
