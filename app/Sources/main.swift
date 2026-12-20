// Tiga Display — menu bar companion for the Zoom75 TIGA custom screen.
//
// It talks to the screen firmware through the Python tools the installer puts in
// ~/Library/Application Support/Tiga (see Meletricks.swift): load the screen,
// change colours and settings live, show a message, set a reminder.

import AppKit

let app = NSApplication.shared
let delegate = AppDelegate()
app.delegate = delegate
app.setActivationPolicy(.accessory)
app.run()
