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
    static let elf = "\(home)/firmware/meletricks.elf"
    /// Copy of the ELF that is running on the keyboard. The live-settings scripts
    /// look up addresses in this one, so rebuilding `elf` without loading it
    /// can never make them write to the wrong place.
    static let loadedElf = "\(home)/firmware/meletricks.loaded.elf"
    static let setTextPy = "\(tools)/set_text.py"
    static let setColorPy = "\(tools)/set_color.py"
    static let setVarPy = "\(tools)/set_var.py"
    static let setReminderPy = "\(tools)/set_reminder.py"
    static let getVarsPy = "\(tools)/get_vars.py"
    static let setStatsPy = "\(tools)/set_stats.py"
    static let setTimePy = "\(tools)/set_time.py"
    static let deviceName = "zoom75 tiga"

    /// True once install.sh has set up the tools and the Bluetooth helper.
    static var installed: Bool {
        let fm = FileManager.default
        return fm.fileExists(atPath: bleApp) && fm.fileExists(atPath: loaderPy) && fm.fileExists(atPath: elf)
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

    /// Runs a script inside the Bluetooth bundle and reports the last log line.
    /// `open -W` does not forward the child's exit code, so success is read from
    /// the runner log the bundle writes.
    private static func runBundle(_ scriptArgs: [String], done: @escaping (String) -> Void) {
        let proc = Process()
        proc.executableURL = URL(fileURLWithPath: "/usr/bin/open")
        proc.arguments = ["-W", "-n", bleApp, "--args"] + scriptArgs
        proc.terminationHandler = { _ in
            let tail = (try? String(contentsOf: runnerLog, encoding: .utf8))?
                .split(whereSeparator: \.isNewline).last.map(String.init) ?? ""
            DispatchQueue.main.async { done(tail) }
        }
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
        runBundle([loaderPy, "upload", elf, "--name", deviceName, "--verify"]) { tail in
            if tail.contains("LIVE") {
                try? FileManager.default.removeItem(atPath: loadedElf)
                try? FileManager.default.copyItem(atPath: elf, toPath: loadedElf)
                done(true, "Custom screen loaded")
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
        runBundle([loaderPy, "verify", elf, "--name", deviceName]) { tail in
            done(tail.contains("LIVE"))
        }
    }

    /// Show a message under the clock live, no reload. Empty text clears it.
    static func setText(_ text: String, done: @escaping (Bool, String) -> Void) {
        runBundle([setTextPy, text.isEmpty ? "--clear" : text]) { tail in
            if tail.contains("set text to") {
                done(true, text.isEmpty ? "Message cleared" : "Message shown")
            } else {
                done(false, failureText(tail))
            }
        }
    }

    /// Set the Clock screen's text and/or background colour live, no reload.
    /// Colours are raw RGB565 values (a preset or a freely picked colour).
    static func setColor(fgRGB: UInt16? = nil, bgRGB: UInt16? = nil,
                         done: @escaping (Bool, String) -> Void) {
        var args = [setColorPy]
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
        runBundle([setVarPy] + vars) { tail in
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
        runBundle([getVarsPy]) { tail in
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
        runBundle([setStatsPy, hex]) { tail in
            done(tail.contains("set stats"), tail.contains("set stats") ? "Statistics restored" : failureText(tail))
        }
    }

    /// Set the keyboard's clock to the Mac's time, no reload.
    static func setTime(done: @escaping (Bool, String) -> Void) {
        runBundle([setTimePy]) { tail in
            done(tail.contains("set time"), tail.contains("set time") ? "Time synced" : failureText(tail))
        }
    }

    /// Put a reminder on the keyboard: the word is rendered on the Mac and the
    /// keyboard's own clock shows it at hour:minute. `nil` text clears it.
    static func setReminder(text: String?, hour: Int = 0, minute: Int = 0,
                            done: @escaping (Bool, String) -> Void) {
        var args = [setReminderPy]
        if let text {
            args += ["--text", text, "--at", String(format: "%02d:%02d", hour, minute)]
        } else {
            args += ["--clear"]
        }
        runBundle(args) { tail in
            if tail.contains("set reminder") {
                done(true, text == nil ? "Reminder cleared" : "Reminder set")
            } else if tail.contains("no reminder page") {
                done(false, "reload the screen first")
            } else {
                done(false, failureText(tail))
            }
        }
    }

    private static func failureText(_ tail: String) -> String {
        if tail.contains("not found") { return "screen not found (is it on?)" }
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
    private var present = false
    private var lastSeen = Date.distantPast
    /// Called once each time the display freshly appears (and auto-load is on).
    var onFreshAppearance: () -> Void = {}
    var enabled = false
    /// Set while a load is running (or just ran) so advertising changes during the
    /// load don't look like a fresh appearance and retrigger it.
    var suppressUntil = Date.distantPast

    override init() {
        super.init()
        central = CBCentralManager(delegate: self, queue: .main)
        Timer.scheduledTimer(withTimeInterval: 2, repeats: true) { [weak self] _ in
            guard let self, self.present else { return }
            // No advertisement for a while → treat as gone; next sighting is fresh.
            if Date().timeIntervalSince(self.lastSeen) > 6 { self.present = false }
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
        guard name == Mele.deviceName else { return }
        lastSeen = Date()
        if !present {
            present = true
            if enabled && Date() >= suppressUntil { onFreshAppearance() }
        }
    }
}
