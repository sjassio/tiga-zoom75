// Tiga Display — menu bar companion for the custom screen of the Zoom75 TIGA and Zoom TKL Dyna.
//
// It talks to the screen firmware through the Python tools the installer puts in
// ~/Library/Application Support/Tiga (see Meletricks.swift): load the screen,
// change colours and settings live, sync the time.

import AppKit

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.accessory)
app.run()
